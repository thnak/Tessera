// SPDX-License-Identifier: MIT
//
// The CPU reference of the NV12 tests: a pattern with every block a different chroma, and the
// published YCbCr-to-RGB equations written out per standard, independent of the renderer's derived
// coefficients (yuv_conversion.hpp).

#pragma once

#include "tessera/rendering/rhi/external_texture.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace tessera::testing::external {

namespace rhi = tessera::rendering::rhi;

using Rgb = std::array<int, 3>;

inline Rgb reference_rgb(int y, int u, int v, rhi::YuvColorInfo info) {
    const bool limited = info.range == rhi::YuvRange::Limited;
    const double luma = limited ? (y - 16) / 219.0 : y / 255.0;
    const double cb = (u - 128) / (limited ? 224.0 : 255.0);
    const double cr = (v - 128) / (limited ? 224.0 : 255.0);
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
    const auto code = [](double value) {
        return static_cast<int>(std::clamp(value, 0.0, 1.0) * 255.0 + 0.5);
    };
    return {code(red), code(green), code(blue)};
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
    [[nodiscard]] int u(std::uint32_t px, std::uint32_t py) const {
        return chroma[static_cast<std::size_t>(py / 2) * width + (px & ~1U)];
    }
    [[nodiscard]] int v(std::uint32_t px, std::uint32_t py) const {
        return chroma[static_cast<std::size_t>(py / 2) * width + (px | 1U)];
    }
};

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

// True where linear chroma filtering reads one block only, so the block's own value is exact.
inline bool inside_block(std::uint32_t px, std::uint32_t py) {
    const auto inner = [](std::uint32_t value) {
        const std::uint32_t offset = value % kBlock;
        return offset >= 2 && offset < kBlock - 2;
    };
    return inner(px) && inner(py);
}

inline constexpr std::array<rhi::YuvColorInfo, 6> kColorInfos{{
    {rhi::YuvMatrix::Bt601, rhi::YuvRange::Limited},
    {rhi::YuvMatrix::Bt601, rhi::YuvRange::Full},
    {rhi::YuvMatrix::Bt709, rhi::YuvRange::Limited},
    {rhi::YuvMatrix::Bt709, rhi::YuvRange::Full},
    {rhi::YuvMatrix::Bt2020, rhi::YuvRange::Limited},
    {rhi::YuvMatrix::Bt2020, rhi::YuvRange::Full},
}};

} // namespace tessera::testing::external
