// SPDX-License-Identifier: MIT
//
// The CPU reference of the NV12 tests: a pattern with every block a different chroma, the chroma
// reconstruction for each siting, and the published YCbCr-to-RGB equations written out per
// standard, independent of the renderer's derived coefficients (yuv_conversion.hpp). Gamut and HDR
// are in color_reference.hpp.

#pragma once

#include "color_reference.hpp"
#include "tessera/rendering/rhi/external_texture.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

namespace tessera::testing::external {

namespace rhi = tessera::rendering::rhi;

using Rgb = std::array<int, 3>;

// The decoded signal in the source's own transfer and primaries, clamped to 0..1.
inline Light reference_signal(double y, double u, double v, rhi::YuvColorInfo info) {
    const bool limited = info.range == rhi::YuvRange::Limited;
    const double luma = limited ? (y - 16.0) / 219.0 : y / 255.0;
    const double cb = (u - 128.0) / (limited ? 224.0 : 255.0);
    const double cr = (v - 128.0) / (limited ? 224.0 : 255.0);
    double red = 0.0;
    double green = 0.0;
    double blue = 0.0;
    switch (info.matrix) {
    case rhi::YuvMatrix::Bt601:
        red = luma + 1.402 * cr;
        green = luma - 0.344136 * cb - 0.714136 * cr;
        blue = luma + 1.772 * cb;
        break;
    case rhi::YuvMatrix::Bt709:
        red = luma + 1.5748 * cr;
        green = luma - 0.187324 * cb - 0.468124 * cr;
        blue = luma + 1.8556 * cb;
        break;
    case rhi::YuvMatrix::Bt2020:
        red = luma + 1.4746 * cr;
        green = luma - 0.164553 * cb - 0.571353 * cr;
        blue = luma + 1.8814 * cb;
        break;
    }
    return {std::clamp(red, 0.0, 1.0), std::clamp(green, 0.0, 1.0), std::clamp(blue, 0.0, 1.0)};
}

inline Rgb rgb_codes(const Light& signal) {
    const auto code = [](double value) { return static_cast<int>(value * 255.0 + 0.5); };
    return {code(signal[0]), code(signal[1]), code(signal[2])};
}

// What the target shows for a luma and a chroma value, which may lie between two codes.
inline Rgb reference_rgb(double y, double u, double v, rhi::YuvColorInfo info) {
    const Light signal = reference_signal(y, u, v, info);
    const bool hdr = info.transfer != rhi::YuvTransfer::Sdr;
    const bool bt2020 = info.primaries == rhi::YuvPrimaries::Bt2020 ||
                        (info.primaries == rhi::YuvPrimaries::Unspecified &&
                         (hdr || info.matrix == rhi::YuvMatrix::Bt2020));
    if (!hdr && !bt2020) {
        return rgb_codes(signal);
    }
    const ReferenceTransfer transfer = !hdr ? ReferenceTransfer::Sdr
                                       : info.transfer == rhi::YuvTransfer::Pq
                                           ? ReferenceTransfer::Pq
                                           : ReferenceTransfer::Hlg;
    const double peak = transfer == ReferenceTransfer::Pq && info.peak_nits > 0.0f
                            ? static_cast<double>(info.peak_nits)
                            : kPeakNits;
    return rgb_codes(reference_sdr(signal, transfer, bt2020, peak));
}

inline bool near_rgb(const Rgb& a, const Rgb& b, int tolerance) {
    return std::abs(a[0] - b[0]) <= tolerance && std::abs(a[1] - b[1]) <= tolerance &&
           std::abs(a[2] - b[2]) <= tolerance;
}

struct Nv12Frame {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> luma;   // width * height
    std::vector<std::uint8_t> chroma; // width * height / 2, interleaved U V

    [[nodiscard]] int y(std::uint32_t px, std::uint32_t py) const {
        return luma[static_cast<std::size_t>(py) * width + px];
    }
    // Channel 0 is U, 1 is V; column and row count chroma samples.
    [[nodiscard]] double chroma_at(std::size_t column, std::size_t row, std::size_t channel) const {
        return chroma[row * width + column * 2 + channel];
    }
};

// The chroma at a luma sample, by linear interpolation between the chroma samples around it. Chroma
// sample n is at luma coordinate 2n on an axis it is co-sited on, and at 2n + 0.5 otherwise.
struct ReferenceChroma {
    double value = 0.0;
    bool blended = false; // from samples that differ
};

inline ReferenceChroma reference_chroma(const Nv12Frame& frame, std::uint32_t px, std::uint32_t py,
                                        std::size_t channel, rhi::ChromaSiting siting) {
    struct Position {
        std::size_t low = 0;
        std::size_t high = 0;
        double weight = 0.0; // of `high`
    };
    const auto locate = [](std::uint32_t luma, bool cosited, std::uint32_t count) {
        const double last = static_cast<double>(count) - 1.0;
        const double at = std::clamp((luma - (cosited ? 0.0 : 0.5)) / 2.0, 0.0, last);
        const auto low = static_cast<std::size_t>(at);
        return Position{low, std::min<std::size_t>(low + 1, count - 1),
                        at - static_cast<double>(low)};
    };
    const Position x = locate(px, siting != rhi::ChromaSiting::Center, frame.width / 2);
    const Position y = locate(py, siting == rhi::ChromaSiting::TopLeft, frame.height / 2);
    const double first = frame.chroma_at(x.low, y.low, channel);
    ReferenceChroma chroma;
    const auto add = [&](std::size_t column, std::size_t row, double weight) {
        const double sample = frame.chroma_at(column, row, channel);
        chroma.value += sample * weight;
        chroma.blended = chroma.blended || (weight > 0.0 && sample != first);
    };
    add(x.low, y.low, (1.0 - x.weight) * (1.0 - y.weight));
    add(x.high, y.low, x.weight * (1.0 - y.weight));
    add(x.low, y.high, (1.0 - x.weight) * y.weight);
    add(x.high, y.high, x.weight * y.weight);
    return chroma;
}

inline constexpr std::uint32_t kBlock = 16;

// Luma changes on every pixel and chroma on every 16-pixel block; `seed` gives another picture.
inline Nv12Frame nv12_pattern(std::uint32_t width, std::uint32_t height, std::uint32_t seed) {
    Nv12Frame frame{width, height, {}, {}};
    for (std::uint32_t row = 0; row < height; ++row) {
        for (std::uint32_t column = 0; column < width; ++column) {
            frame.luma.push_back(
                static_cast<std::uint8_t>(20 + (column * 3 + row * 5 + seed * 71) % 210));
        }
    }
    for (std::uint32_t row = 0; row < height / 2; ++row) {
        for (std::uint32_t column = 0; column < width / 2; ++column) {
            const std::uint32_t block = column * 2 / kBlock + row * 2 / kBlock * 5 + seed;
            frame.chroma.push_back(static_cast<std::uint8_t>(30 + block * 53 % 200));
            frame.chroma.push_back(static_cast<std::uint8_t>(30 + block * 97 % 200));
        }
    }
    return frame;
}

// How far a drawn pixel is from the CPU conversion, as its largest channel difference. Where the
// chroma is interpolated, the sampler may round it by a code (lavapipe filters in 8 bits), which a
// saturated or HDR colour magnifies; the pixel may then be anywhere such a chroma gives.
inline int pixel_error(const Rgb& got, const Nv12Frame& frame, std::uint32_t px, std::uint32_t py,
                       rhi::YuvColorInfo info) {
    const ReferenceChroma u = reference_chroma(frame, px, py, 0, info.siting);
    const ReferenceChroma v = reference_chroma(frame, px, py, 1, info.siting);
    const double slack = u.blended || v.blended ? 1.0 : 0.0;
    Rgb low = reference_rgb(frame.y(px, py), u.value, v.value, info);
    Rgb high = low;
    for (const double du : {-slack, slack}) {
        for (const double dv : {-slack, slack}) {
            const Rgb at = reference_rgb(frame.y(px, py), u.value + du, v.value + dv, info);
            for (std::size_t channel = 0; channel < 3; ++channel) {
                low[channel] = std::min(low[channel], at[channel]);
                high[channel] = std::max(high[channel], at[channel]);
            }
        }
    }
    int worst = 0;
    for (std::size_t channel = 0; channel < 3; ++channel) {
        worst = std::max({worst, low[channel] - got[channel], got[channel] - high[channel]});
    }
    return worst;
}

inline std::string color_label(rhi::YuvColorInfo info) {
    return "matrix " + std::to_string(static_cast<int>(info.matrix)) + " range " +
           std::to_string(static_cast<int>(info.range)) + " primaries " +
           std::to_string(static_cast<int>(info.primaries)) + " transfer " +
           std::to_string(static_cast<int>(info.transfer)) + " siting " +
           std::to_string(static_cast<int>(info.siting)) +
           (info.peak_nits > 0.0f ? " peak " + std::to_string(static_cast<int>(info.peak_nits))
                                  : "");
}

inline constexpr std::array<rhi::YuvColorInfo, 17> kColorInfos{{
    {rhi::YuvMatrix::Bt601, rhi::YuvRange::Limited},
    {rhi::YuvMatrix::Bt601, rhi::YuvRange::Full},
    {rhi::YuvMatrix::Bt709, rhi::YuvRange::Limited},
    {rhi::YuvMatrix::Bt709, rhi::YuvRange::Full},
    {rhi::YuvMatrix::Bt2020, rhi::YuvRange::Limited},
    {rhi::YuvMatrix::Bt2020, rhi::YuvRange::Full},
    // The other sitings, on the plain path.
    {rhi::YuvMatrix::Bt709, rhi::YuvRange::Limited, rhi::YuvPrimaries::Unspecified,
     rhi::YuvTransfer::Sdr, rhi::ChromaSiting::Center},
    {rhi::YuvMatrix::Bt709, rhi::YuvRange::Limited, rhi::YuvPrimaries::Unspecified,
     rhi::YuvTransfer::Sdr, rhi::ChromaSiting::TopLeft},
    // The primaries given apart from the matrix.
    {rhi::YuvMatrix::Bt2020, rhi::YuvRange::Limited, rhi::YuvPrimaries::Bt709},
    {rhi::YuvMatrix::Bt709, rhi::YuvRange::Limited, rhi::YuvPrimaries::Bt2020},
    // HDR: as streams carry it, full range, and with BT.709 primaries.
    {rhi::YuvMatrix::Bt2020, rhi::YuvRange::Limited, rhi::YuvPrimaries::Bt2020,
     rhi::YuvTransfer::Pq, rhi::ChromaSiting::TopLeft},
    {rhi::YuvMatrix::Bt2020, rhi::YuvRange::Limited, rhi::YuvPrimaries::Bt2020,
     rhi::YuvTransfer::Hlg, rhi::ChromaSiting::TopLeft},
    {rhi::YuvMatrix::Bt2020, rhi::YuvRange::Full, rhi::YuvPrimaries::Unspecified,
     rhi::YuvTransfer::Pq},
    {rhi::YuvMatrix::Bt709, rhi::YuvRange::Limited, rhi::YuvPrimaries::Bt709, rhi::YuvTransfer::Pq},
    // The peak a PQ stream names: brighter and darker than the assumed one, and below SDR white.
    {rhi::YuvMatrix::Bt2020, rhi::YuvRange::Limited, rhi::YuvPrimaries::Bt2020,
     rhi::YuvTransfer::Pq, rhi::ChromaSiting::TopLeft, 4000.0f},
    {rhi::YuvMatrix::Bt2020, rhi::YuvRange::Limited, rhi::YuvPrimaries::Bt2020,
     rhi::YuvTransfer::Pq, rhi::ChromaSiting::TopLeft, 400.0f},
    {rhi::YuvMatrix::Bt2020, rhi::YuvRange::Limited, rhi::YuvPrimaries::Bt2020,
     rhi::YuvTransfer::Pq, rhi::ChromaSiting::TopLeft, 100.0f},
}};

// The channel difference a GPU may have. HDR goes through several `pow` calls per channel.
inline int color_tolerance(rhi::YuvColorInfo info) {
    return info.transfer == rhi::YuvTransfer::Sdr ? 1 : 2;
}

} // namespace tessera::testing::external
