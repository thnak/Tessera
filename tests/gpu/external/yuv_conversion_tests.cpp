// SPDX-License-Identifier: MIT
//
// The renderer's YUV-to-RGB coefficients (yuv_conversion.hpp) against the published equations, for
// every matrix and range over a grid of codes; the colour description it hands the shader; and the
// HDR reference of the pixel tests against the values its standards publish.

#include "tessera/rendering/gpu/yuv_conversion.hpp"
#include "tessera/testing/err_stream.hpp"
#include "yuv_reference.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace {

using namespace tessera::rendering;
using namespace tessera::testing::external;

Rgb convert(const gpu::YuvToRgb& matrix, int y, int u, int v) {
    const std::array<double, 4> yuv{y / 255.0, u / 255.0, v / 255.0, 1.0};
    const auto channel = [&](const std::array<float, 4>& row) {
        double value = 0.0;
        for (std::size_t index = 0; index < row.size(); ++index) {
            value += static_cast<double>(row[index]) * yuv[index];
        }
        return static_cast<int>(std::clamp(value, 0.0, 1.0) * 255.0 + 0.5);
    };
    return {channel(matrix.red), channel(matrix.green), channel(matrix.blue)};
}

} // namespace

int main() {
    int failures = 0;
    const auto expect = [&](bool condition, const char* what) {
        if (!condition) {
            tessera::testing::err() << "yuv_conversion: FAIL " << what << "\n";
            ++failures;
        }
    };
    for (const rhi::YuvColorInfo info : kColorInfos) {
        const gpu::YuvToRgb matrix = gpu::yuv_to_rgb(info);
        bool matches = true;
        for (int y = 0; y < 256; y += 15) {
            for (int u = 0; u < 256; u += 15) {
                for (int v = 0; v < 256; v += 15) {
                    matches = matches && near_rgb(convert(matrix, y, u, v),
                                                  rgb_codes(reference_signal(y, u, v, info)), 1);
                }
            }
        }
        expect(matches, "coefficients differ from the published equations");
        const bool limited = info.range == rhi::YuvRange::Limited;
        expect(convert(matrix, limited ? 16 : 0, 128, 128) == Rgb{0, 0, 0}, "black");
        expect(convert(matrix, limited ? 235 : 255, 128, 128) == Rgb{255, 255, 255}, "white");
    }
    // P010: the same colours from 10-bit codes, which a sample holds in its upper bits.
    for (const rhi::YuvColorInfo info : kColorInfos) {
        const gpu::YuvToRgb matrix = gpu::yuv_to_rgb(info, rhi::ExternalTextureFormat::P010);
        const bool limited = info.range == rhi::YuvRange::Limited;
        const auto deep = [&](int y, int u, int v) {
            const std::array<double, 4> yuv{y * 64 / 65535.0, u * 64 / 65535.0, v * 64 / 65535.0,
                                            1.0};
            Light out{};
            std::size_t channel = 0;
            for (const auto& row : {matrix.red, matrix.green, matrix.blue}) {
                for (std::size_t index = 0; index < row.size(); ++index) {
                    out[channel] += static_cast<double>(row[index]) * yuv[index];
                }
                ++channel;
            }
            return out;
        };
        const auto is = [](const Light& light, double value) {
            return std::abs(light[0] - value) < 1e-5 && std::abs(light[1] - value) < 1e-5 &&
                   std::abs(light[2] - value) < 1e-5;
        };
        expect(is(deep(limited ? 64 : 0, 512, 512), 0.0), "10-bit black");
        expect(is(deep(limited ? 940 : 1023, 512, 512), 1.0), "10-bit white");
        // One code is a quarter of an 8-bit step, so none of the 10 bits is lost on the way.
        expect(is(deep(limited ? 65 : 1, 512, 512), 1.0 / (limited ? 876.0 : 1023.0)),
               "one 10-bit code");
        bool matches = true;
        for (int y = 64; limited && y <= 940; y += 73) {
            for (int u = 64; u <= 960; u += 64) {
                const Light want = reference_signal(y / 4.0, u / 4.0, (1024 - u) / 4.0, info);
                const Light got = deep(y, u, 1024 - u);
                for (std::size_t channel = 0; channel < 3; ++channel) {
                    matches = matches &&
                              std::abs(std::clamp(got[channel], 0.0, 1.0) - want[channel]) < 1e-4;
                }
            }
        }
        expect(matches, "10-bit coefficients differ from the published equations");
    }
    // BT.709 limited full red is Y 63, Cb 102, Cr 240.
    expect(near_rgb(convert(gpu::yuv_to_rgb({}), 63, 102, 240), {255, 0, 0}, 2), "BT.709 red");

    // The colour description. Quarter texels, because a co-sited chroma sample is half a luma texel
    // before the middle of its block.
    const auto block = [](rhi::YuvColorInfo info) {
        gpu::Nv12PushConstants push;
        push.set_color(info);
        return push;
    };
    using Offset = std::array<float, 2>;
    expect(block({}).chroma_offset == Offset{0.25f, 0.0f}, "the default siting is left");
    rhi::YuvColorInfo sited;
    sited.siting = rhi::ChromaSiting::Center;
    expect(block(sited).chroma_offset == Offset{0.0f, 0.0f}, "centre siting");
    sited.siting = rhi::ChromaSiting::TopLeft;
    expect(block(sited).chroma_offset == Offset{0.25f, 0.25f}, "top-left siting");
    expect(block({}).wide_gamut == 0.0f && block({}).transfer == 0.0f, "BT.709 stays unconverted");
    expect(block({rhi::YuvMatrix::Bt601}).wide_gamut == 0.0f, "BT.601 stays unconverted");
    expect(block({rhi::YuvMatrix::Bt2020}).wide_gamut == 1.0f, "the BT.2020 matrix implies them");
    rhi::YuvColorInfo named{rhi::YuvMatrix::Bt2020, rhi::YuvRange::Limited,
                            rhi::YuvPrimaries::Bt709};
    expect(block(named).wide_gamut == 0.0f, "named primaries win over the matrix");
    rhi::YuvColorInfo hdr;
    hdr.transfer = rhi::YuvTransfer::Hlg;
    expect(block(hdr).wide_gamut == 1.0f && block(hdr).transfer == 2.0f, "HDR implies BT.2020");

    // Rep. ITU-R BT.2408 table 1: reference white is 203 cd/m2, 58% PQ and 75% HLG.
    const auto close = [](double a, double b, double tolerance) {
        return std::abs(a - b) <= tolerance;
    };
    expect(close(st2084_inverse_eotf(203.0), 0.58, 0.005), "58% PQ is reference white");
    expect(close(st2084_eotf(1.0), 10000.0, 1e-6) && st2084_eotf(0.0) == 0.0, "the PQ range");
    expect(close(st2084_eotf(st2084_inverse_eotf(100.0)), 100.0, 1e-9), "PQ round trip");
    expect(close(hlg_eotf({0.75, 0.75, 0.75})[1], 203.0, 1.0), "75% HLG is reference white");
    expect(close(hlg_eotf({1.0, 1.0, 1.0})[1], 1000.0, 0.01), "the HLG peak");
    // The curve: identity below the knee, monotonic, and the mastering peak becomes SDR white.
    expect(close(eetf_nits(20.0), 20.0, 1e-9), "the tone curve keeps dark values");
    expect(close(eetf_nits(kPeakNits), kWhiteNits, 1e-6), "the tone curve ends at SDR white");
    bool monotonic = true;
    for (double nits = 1.0; nits < kPeakNits; nits += 1.0) {
        monotonic = monotonic && eetf_nits(nits + 1.0) > eetf_nits(nits);
    }
    expect(monotonic, "the tone curve is monotonic");
    // The curve's end points the shader gets, for the peaks a stream may name.
    for (const float nits : {0.0f, 400.0f, 1000.0f, 4000.0f, 10000.0f}) {
        const gpu::ToneCurve curve = gpu::tone_curve(nits);
        const double peak = nits > 0.0f ? static_cast<double>(nits) : kPeakNits;
        const double source = st2084_inverse_eotf(peak);
        const double max_lum = st2084_inverse_eotf(kWhiteNits) / source;
        expect(close(curve.peak, peak, 1e-3) && close(curve.peak_pq, source, 1e-6) &&
                   close(curve.max_lum, max_lum, 1e-6) &&
                   close(curve.knee, 1.5 * max_lum - 0.5, 1e-6),
               "the tone curve ends at the peak of the stream");
        expect(close(eetf_nits(peak, peak), kWhiteNits, 1e-6), "which becomes SDR white");
    }
    expect(gpu::tone_curve(100.0f).knee == 1.0f, "a stream darker than SDR white has no curve");
    rhi::YuvColorInfo relative;
    relative.transfer = rhi::YuvTransfer::Hlg;
    relative.peak_nits = 4000.0f;
    expect(block(relative).tone.peak == 1000.0f, "HLG has no peak of its own");
    // Rep. ITU-R BT.2407 equation 1, published to four digits.
    const Light red = bt2020_to_bt709({1.0, 0.0, 0.0});
    const Light green = bt2020_to_bt709({0.0, 1.0, 0.0});
    const Light blue = bt2020_to_bt709({0.0, 0.0, 1.0});
    const auto near_light = [&](const Light& a, const Light& b) {
        return close(a[0], b[0], 5.1e-5) && close(a[1], b[1], 5.1e-5) && close(a[2], b[2], 5.1e-5);
    };
    expect(near_light(red, {1.6605, -0.1246, -0.0182}), "BT.2020 red in BT.709");
    expect(near_light(green, {-0.5876, 1.1329, -0.1006}), "BT.2020 green in BT.709");
    expect(near_light(blue, {-0.0728, -0.0083, 1.1187}), "BT.2020 blue in BT.709");
    return failures == 0 ? 0 : 1;
}
