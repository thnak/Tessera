// SPDX-License-Identifier: MIT
//
// Shared pieces of the matrix chart group (heatmap, treemap, box plot, range bar, range area,
// timeline; docs/design/chart-matrix-types.md): the diagnostic record the layout units fill, colour
// helpers and the invalid-index sentinel. Pure, locale-free, no clock.

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/rendering/rhi/geometry.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace tessera::ui::chart {

inline constexpr std::size_t kMatrixNone = static_cast<std::size_t>(-1);

inline constexpr std::string_view kMatrixData = "TESSERA_CHART_MATRIX_DATA";
inline constexpr std::string_view kMatrixRange = "TESSERA_CHART_MATRIX_RANGE";
inline constexpr std::string_view kMatrixScale = "TESSERA_CHART_MATRIX_SCALE";
inline constexpr std::string_view kMatrixTree = "TESSERA_CHART_MATRIX_TREE";
inline constexpr std::string_view kMatrixTime = "TESSERA_CHART_MATRIX_TIME";

struct MatrixDiagnostic {
    std::string_view code; // one of the constants above
    std::string path;      // for example "values[2][3]" or "series[0].items[1]"
    std::string message;   // one sentence for the developer
};

// Linear mix of two colours in sRGB bytes, rounded; t is clamped to 0..1.
[[nodiscard]] rendering::path::Rgba8 matrix_mix(rendering::path::Rgba8 a, rendering::path::Rgba8 b,
                                                float t) noexcept;
// Relative luminance 0..1 (sRGB weights, no gamma: stable and cheap).
[[nodiscard]] float matrix_luminance(rendering::path::Rgba8 c) noexcept;
// Near-black or near-white, whichever reads better over `background`.
[[nodiscard]] rendering::path::Rgba8 matrix_contrast(rendering::path::Rgba8 background) noexcept;
// "37.5" for 37.5 percent: one decimal, trailing zero kept, no sign or unit.
[[nodiscard]] std::string matrix_percent(double percent);
// The colour with its alpha scaled by `opacity` (clamped, non-finite keeps 1).
[[nodiscard]] rendering::path::Rgba8 matrix_with_opacity(rendering::path::Rgba8 c,
                                                         float opacity) noexcept;

} // namespace tessera::ui::chart
