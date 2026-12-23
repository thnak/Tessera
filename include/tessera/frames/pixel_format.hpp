// SPDX-License-Identifier: MIT
//
// What a frame's bytes mean (docs/design/frame-handles.md, issue #1836): the sample layout a
// source declares, so the GPU conversion stage converts it or refuses it, never guesses.

#pragma once

#include <cstddef>
#include <cstdint>

namespace tessera::frames {

enum class PixelFormat : std::uint8_t {
    Gray8,
    Gray16,
    Rgba8,
    Bgra8,
    Rgb8,
    Bgr8,
    Bayer8,
    Bayer16, // any Bayer depth above 8, see SensorInfo::bit_depth
    Nv12,    // the luma plane, then the interleaved half-resolution Cb/Cr plane at the same pitch
    Yuy2,    // Y0 Cb Y1 Cr
};

// The colour filter of the top-left 2x2 block, read left to right, top to bottom.
enum class CfaPattern : std::uint8_t { Rggb, Bggr, Grbg, Gbrg };

enum class SamplePacking : std::uint8_t {
    LsbAligned, // one sample per 8- or 16-bit word, value in the low bits
    MsbAligned, // one sample per word, value in the high bits
    Packed,     // GenICam PFNC "p" forms: 10 or 12 bits back to back, lowest bit first
};

// How a grey or Bayer sample is stored. Zeros mean the plain case: the full width of the word,
// black at 0 and white at the largest value of the depth.
struct SensorInfo {
    std::uint8_t bit_depth = 0;
    CfaPattern cfa = CfaPattern::Rggb;
    SamplePacking packing = SamplePacking::LsbAligned;
    std::uint16_t black_level = 0;
    std::uint16_t white_level = 0;
};

[[nodiscard]] constexpr bool is_bayer(PixelFormat format) noexcept {
    return format == PixelFormat::Bayer8 || format == PixelFormat::Bayer16;
}

// Grey and Bayer: the formats levels and the display table apply to.
[[nodiscard]] constexpr bool is_sensor_format(PixelFormat format) noexcept {
    return is_bayer(format) || format == PixelFormat::Gray8 || format == PixelFormat::Gray16;
}

// Bytes per pixel of one row of the first plane. A packed row is narrower, see
// ImageDesc::row_bytes.
[[nodiscard]] constexpr std::size_t bytes_per_pixel(PixelFormat format) noexcept {
    switch (format) {
    case PixelFormat::Gray8:
    case PixelFormat::Bayer8:
    case PixelFormat::Nv12:
        return 1;
    case PixelFormat::Gray16:
    case PixelFormat::Bayer16:
    case PixelFormat::Yuy2:
        return 2;
    case PixelFormat::Rgb8:
    case PixelFormat::Bgr8:
        return 3;
    case PixelFormat::Rgba8:
    case PixelFormat::Bgra8:
        return 4;
    }
    return 4;
}

} // namespace tessera::frames
