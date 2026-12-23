// SPDX-License-Identifier: MIT
//
// The band layout and push block of a conversion, shared by the capability query and the converter.

#pragma once

#include "tessera/frames/frame_converter.hpp"

#include <cstddef>
#include <cstdint>

namespace tessera::frames::detail {

// Matches the block in shaders/frame_convert.comp.
struct ConvertPush {
    std::uint32_t width, height, first_row, rows, in_first_row, in_pitch;
    std::uint32_t chroma_base, chroma_first_row, out_pitch_words, mode, depth, sample_bytes, shift;
    std::uint32_t packed_samples, cfa_red, swap_red_blue, low, high, use_lut;
    float chroma_offset_x, chroma_offset_y, wide_gamut, luma_scale, red_v, green_u, green_v;
    float blue_u, red_offset, green_offset, blue_offset;
};
static_assert(sizeof(ConvertPush) == 120, "must match the shader's block");

// The source rows one band reads and where they land in its buffer.
struct Band {
    std::uint32_t first_row = 0; // output rows
    std::uint32_t rows = 0;
    std::uint32_t in_first_row = 0;
    std::uint32_t in_rows = 0;
    std::uint32_t chroma_first_row = 0;
    std::uint32_t chroma_rows = 0;
};

struct ConvertPlan {
    std::uint32_t band_rows = 0;
    std::uint32_t band_count = 0;
    std::size_t in_pitch = 0;
    std::size_t out_pitch = 0;

    [[nodiscard]] Band band(const ImageDesc& desc, std::uint32_t index) const noexcept;
    [[nodiscard]] std::size_t input_bytes(const Band& band) const noexcept {
        return in_pitch * (static_cast<std::size_t>(band.in_rows) + band.chroma_rows);
    }
    [[nodiscard]] std::size_t output_bytes(const ImageDesc& desc) const noexcept {
        return out_pitch * (desc.height < band_rows ? desc.height : band_rows);
    }
    [[nodiscard]] std::size_t total_bytes(const ImageDesc& desc) const noexcept;
};

// `band_count` is 0 when a row does not fit `max_band_bytes`.
[[nodiscard]] ConvertPlan plan_conversion(const ImageDesc& desc,
                                          std::size_t max_band_bytes) noexcept;

[[nodiscard]] ConvertPush make_push(const ImageDesc& desc, const DisplaySettings& settings,
                                    const ConvertPlan& plan, const Band& band) noexcept;

} // namespace tessera::frames::detail
