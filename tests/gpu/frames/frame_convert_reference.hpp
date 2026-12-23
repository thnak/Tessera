// SPDX-License-Identifier: MIT
//
// A CPU reference for the conversion kernel, written from the format definitions and the video
// standards rather than from the shader: samples are unpacked bit by bit, a missing Bayer colour
// is the mean of its neighbours of that colour, and YUV is the analogue Y'PbPr equations.

#pragma once

#include "tessera/frames/frame_converter.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace tessera::tests::frame_convert {

namespace frames = tessera::frames;
namespace rhi = tessera::rendering::rhi;
using Pixels = std::vector<std::uint8_t>; // RGBA8, tightly packed

// Deterministic bytes; grey and Bayer samples stay inside their declared depth and position.
inline std::vector<std::uint8_t> synthetic(const frames::ImageDesc& desc) {
    std::vector<std::uint8_t> bytes(desc.byte_size());
    std::uint32_t state = 0x1836U + desc.width;
    const auto next = [&state] {
        state = state * 1664525U + 1013904223U;
        return state >> 12U;
    };
    for (std::uint8_t& byte : bytes) {
        byte = static_cast<std::uint8_t>(next());
    }
    const bool words = frames::is_sensor_format(desc.format) &&
                       frames::bytes_per_pixel(desc.format) == 2 &&
                       desc.sensor.packing != frames::SamplePacking::Packed;
    if (words) {
        const std::uint32_t mask = (1U << desc.bit_depth()) - 1U;
        const std::uint32_t shift = desc.sensor.packing == frames::SamplePacking::MsbAligned
                                        ? 16U - desc.bit_depth()
                                        : 0U;
        for (std::size_t y = 0; y < desc.height; ++y) {
            for (std::size_t x = 0; x < desc.width; ++x) {
                const std::size_t at = y * desc.pitch() + 2 * x;
                const std::uint32_t value = (next() & mask) << shift;
                bytes[at] = static_cast<std::uint8_t>(value);
                bytes[at + 1] = static_cast<std::uint8_t>(value >> 8U);
            }
        }
    }
    return bytes;
}

inline std::uint32_t raw_sample(const frames::ImageDesc& desc,
                                std::span<const std::uint8_t> bytes, std::uint32_t x,
                                std::uint32_t y) {
    const std::uint8_t* const row = bytes.data() + y * desc.pitch();
    const std::uint32_t depth = desc.bit_depth();
    if (desc.sensor.packing == frames::SamplePacking::Packed) {
        std::uint32_t value = 0;
        for (std::uint32_t bit = 0; bit < depth; ++bit) {
            const std::size_t at = std::size_t{x} * depth + bit;
            value |= ((row[at / 8] >> (at % 8)) & 1U) << bit;
        }
        return value;
    }
    if (frames::bytes_per_pixel(desc.format) == 1) {
        return row[x];
    }
    const std::uint32_t word = row[2 * x] + 256U * row[2 * x + 1];
    return desc.sensor.packing == frames::SamplePacking::MsbAligned ? word >> (16U - depth) : word;
}

// 0 red, 1 green, 2 blue, from the pattern's name.
inline int colour_of(frames::CfaPattern pattern, std::uint32_t x, std::uint32_t y) {
    constexpr std::array<std::array<int, 4>, 4> kBlocks{
        {{0, 1, 1, 2}, {2, 1, 1, 0}, {1, 0, 2, 1}, {1, 2, 0, 1}}};
    return kBlocks[static_cast<std::size_t>(pattern)][(y % 2) * 2 + x % 2];
}

inline std::array<std::uint32_t, 3> demosaiced(const frames::ImageDesc& desc,
                                               std::span<const std::uint8_t> bytes,
                                               std::uint32_t x, std::uint32_t y) {
    std::array<std::uint32_t, 3> sum{};
    std::array<std::uint32_t, 3> count{};
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            // Reflected about the edge sample, which keeps the colour of the position.
            const auto reflect = [](int i, int n) { return i < 0 ? -i : i >= n ? 2 * n - 2 - i : i; };
            const int nx = reflect(static_cast<int>(x) + dx, static_cast<int>(desc.width));
            const int ny = reflect(static_cast<int>(y) + dy, static_cast<int>(desc.height));
            const int colour = colour_of(desc.sensor.cfa, static_cast<std::uint32_t>(x + 2 + dx),
                                         static_cast<std::uint32_t>(y + 2 + dy));
            sum[colour] += raw_sample(desc, bytes, static_cast<std::uint32_t>(nx),
                                      static_cast<std::uint32_t>(ny));
            ++count[colour];
        }
    }
    const int own = colour_of(desc.sensor.cfa, x, y);
    std::array<std::uint32_t, 3> out{};
    for (int c = 0; c < 3; ++c) {
        out[c] = c == own ? raw_sample(desc, bytes, x, y)
                          : static_cast<std::uint32_t>(
                                std::floor(static_cast<double>(sum[c]) / count[c] + 0.5));
    }
    return out;
}

inline std::uint8_t shown(const frames::ImageDesc& desc, const frames::DisplaySettings& settings,
                          std::uint32_t value, int channel) {
    double low = desc.sensor.black_level;
    double high = desc.sensor.white_level != 0 ? desc.sensor.white_level
                                               : (1U << desc.bit_depth()) - 1U;
    if (settings.window) {
        low = settings.window->low;
        high = settings.window->high;
    }
    const double t = std::clamp((value - low) / (high - low), 0.0, 1.0);
    if (settings.lut != nullptr) {
        const auto index = static_cast<std::size_t>(std::floor(t * 4095.0 + 0.5));
        return static_cast<std::uint8_t>((*settings.lut)[index] >> (8 * channel));
    }
    return static_cast<std::uint8_t>(std::floor(t * 255.0 + 0.5));
}

inline double srgb_decode(double v) {
    return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
}
inline double srgb_encode(double v) {
    return v <= 0.0031308 ? v * 12.92 : 1.055 * std::pow(v, 1.0 / 2.4) - 0.055;
}

inline std::array<std::uint8_t, 3> yuv_pixel(const frames::ImageDesc& desc,
                                             std::span<const std::uint8_t> bytes, std::uint32_t x,
                                             std::uint32_t y) {
    const bool planar = desc.format == frames::PixelFormat::Nv12;
    const std::size_t pitch = desc.pitch();
    const double luma = bytes[y * pitch + (planar ? x : 2 * x)];
    // Where this pixel falls on the chroma grid: a left or top-left sample sits on an even luma
    // column, a centred one between two.
    const bool centre_x = desc.color.siting == rhi::ChromaSiting::Center;
    const bool top_y = desc.color.siting == rhi::ChromaSiting::TopLeft;
    const double columns = desc.width / 2;
    const double rows = planar ? desc.height / 2 : desc.height;
    const double cx = std::clamp((x - (centre_x ? 0.5 : 0.0)) / 2.0, 0.0, columns - 1);
    const double cy = planar ? std::clamp((y - (top_y ? 0.0 : 0.5)) / 2.0, 0.0, rows - 1) : y;
    const auto chroma = [&](std::size_t i, std::size_t j, std::size_t which) -> double {
        return planar ? bytes[(desc.height + j) * pitch + 2 * i + which]
                      : bytes[j * pitch + 4 * i + 1 + 2 * which];
    };
    std::array<double, 2> uv{};
    const auto i0 = static_cast<std::size_t>(cx);
    const auto j0 = static_cast<std::size_t>(cy);
    const auto i1 = std::min(i0 + 1, static_cast<std::size_t>(columns) - 1);
    const auto j1 = std::min(j0 + 1, static_cast<std::size_t>(rows) - 1);
    const double fx = cx - static_cast<double>(i0);
    const double fy = cy - static_cast<double>(j0);
    for (std::size_t c = 0; c < 2; ++c) {
        uv[c] = (chroma(i0, j0, c) * (1 - fx) + chroma(i1, j0, c) * fx) * (1 - fy) +
                (chroma(i0, j1, c) * (1 - fx) + chroma(i1, j1, c) * fx) * fy;
    }
    const bool full = desc.color.range == rhi::YuvRange::Full;
    const double ey = full ? luma / 255.0 : (luma - 16.0) / 219.0;
    const double pb = (uv[0] - 128.0) / (full ? 255.0 : 224.0);
    const double pr = (uv[1] - 128.0) / (full ? 255.0 : 224.0);
    double kr = 0.2126;
    double kb = 0.0722;
    if (desc.color.matrix == rhi::YuvMatrix::Bt601) {
        kr = 0.299;
        kb = 0.114;
    } else if (desc.color.matrix == rhi::YuvMatrix::Bt2020) {
        kr = 0.2627;
        kb = 0.0593;
    }
    const double r = ey + 2 * (1 - kr) * pr;
    const double b = ey + 2 * (1 - kb) * pb;
    const double g = (ey - kr * r - kb * b) / (1 - kr - kb);
    std::array<double, 3> rgb{std::clamp(r, 0.0, 1.0), std::clamp(g, 0.0, 1.0),
                              std::clamp(b, 0.0, 1.0)};
    // Clamping R and B after deriving G, as a matrix implementation does.
    if (desc.color.matrix == rhi::YuvMatrix::Bt2020) {
        const std::array<double, 3> l{srgb_decode(rgb[0]), srgb_decode(rgb[1]),
                                      srgb_decode(rgb[2])};
        rgb = {1.660491 * l[0] - 0.587641 * l[1] - 0.072850 * l[2],
               -0.124550 * l[0] + 1.132900 * l[1] - 0.008349 * l[2],
               -0.018151 * l[0] - 0.100579 * l[1] + 1.118730 * l[2]};
        for (double& v : rgb) {
            v = srgb_encode(std::clamp(v, 0.0, 1.0));
        }
    }
    std::array<std::uint8_t, 3> out{};
    for (std::size_t c = 0; c < 3; ++c) {
        out[c] = static_cast<std::uint8_t>(std::floor(rgb[c] * 255.0 + 0.5));
    }
    return out;
}

inline Pixels reference_region(const frames::ImageDesc& desc, std::span<const std::uint8_t> bytes,
                               const frames::DisplaySettings& settings, std::uint32_t left,
                               std::uint32_t top, std::uint32_t width, std::uint32_t height) {
    using Format = frames::PixelFormat;
    Pixels out;
    out.reserve(std::size_t{width} * height * 4);
    for (std::uint32_t y = top; y < top + height; ++y) {
        for (std::uint32_t x = left; x < left + width; ++x) {
            std::array<std::uint8_t, 4> pixel{0, 0, 0, 255};
            if (frames::is_bayer(desc.format)) {
                const auto rgb = demosaiced(desc, bytes, x, y);
                for (int c = 0; c < 3; ++c) {
                    pixel[c] = shown(desc, settings, rgb[c], c);
                }
            } else if (frames::is_sensor_format(desc.format)) {
                for (int c = 0; c < 3; ++c) {
                    pixel[c] = shown(desc, settings, raw_sample(desc, bytes, x, y), c);
                }
            } else if (desc.format == Format::Nv12 || desc.format == Format::Yuy2) {
                const auto rgb = yuv_pixel(desc, bytes, x, y);
                std::copy(rgb.begin(), rgb.end(), pixel.begin());
            } else {
                const std::size_t size = frames::bytes_per_pixel(desc.format);
                const std::uint8_t* const at = bytes.data() + y * desc.pitch() + x * size;
                std::copy(at, at + size, pixel.begin());
                if (desc.format == Format::Bgr8 || desc.format == Format::Bgra8) {
                    std::swap(pixel[0], pixel[2]);
                }
            }
            out.insert(out.end(), pixel.begin(), pixel.end());
        }
    }
    return out;
}

inline Pixels reference(const frames::ImageDesc& desc, std::span<const std::uint8_t> bytes,
                        const frames::DisplaySettings& settings) {
    return reference_region(desc, bytes, settings, 0, 0, desc.width, desc.height);
}

} // namespace tessera::tests::frame_convert
