// SPDX-License-Identifier: MIT
//
// Curve and dash geometry of the options-object chart API (docs/design/chart-options-api.md):
// pure builders from points to path segments and polylines. Pure: no clock, no allocation beyond
// the returned vectors, same inputs give the same bytes on every host.
//
//  - Curves for line and area: Straight, Smooth (uniform Catmull-Rom as cubic Beziers), Monotone
//    (monotone cubic, Fritsch-Carlson tangents: never overshoots the data, the right choice for
//    values that must not dip below a baseline) and Stepline (hold the value, then jump).
//  - Gaps: a point with a non-finite x or y splits the line into runs; each run is its own
//    sub-path and a run of one point draws no line (a marker may still draw it).
//  - Dashes: the CPU path seam has no dash style, so the chart layer splits a polyline into its
//    "on" pieces analytically (dash_polyline, dash_spans). The GPU path scene takes the same
//    pattern natively (up to path::kGpuMaxDashEntries entries and an animatable phase);
//    chart_gpu_stroke builds that shape so a GPU route needs no second implementation of the
//    pattern rules.

#pragma once

#include "tessera/rendering/path/gpu_path_scene.hpp"
#include "tessera/rendering/path/path_model.hpp"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace tessera::ui::chart {

namespace path = tessera::rendering::path;

enum class ChartCurve : std::uint8_t { Straight, Smooth, Monotone, Stepline };

[[nodiscard]] std::string_view chart_curve_name(ChartCurve curve) noexcept;

// Sub-paths for the open line through `points`: per run, a move_to and then line_to (Straight,
// Stepline) or cubic_to (Smooth, Monotone) segments.
[[nodiscard]] std::vector<path::PathSegment> build_curve_path(std::span<const path::PointF> points,
                                                              ChartCurve curve);

// The area under the curve: per run, the curve, then down to `baseline_y`, back to the run's
// first x and a close. A run of one point has no area.
[[nodiscard]] std::vector<path::PathSegment> build_area_path(std::span<const path::PointF> points,
                                                             ChartCurve curve, float baseline_y);

// Flattens a segment stream into one polyline per sub-path; every cubic or quad is cut into
// `steps` chords (1..64). A close repeats the first point.
[[nodiscard]] std::vector<std::vector<path::PointF>>
flatten_segments(std::span<const path::PathSegment> segments, int steps = 12);

// The pattern the chart layer and the GPU scene both use: entries that are not finite or negative
// make the whole pattern solid (empty); odd counts repeat; more than path::kGpuMaxDashEntries are
// truncated; all zero is solid.
[[nodiscard]] std::vector<float> chart_dash_pattern(std::span<const float> dash_array);

// True when every entry is finite and not negative and there are at most path::kGpuMaxDashEntries
// of them: what validation accepts without a warning.
[[nodiscard]] bool chart_dash_array_valid(std::span<const float> dash_array) noexcept;

struct ChartDashSpan {
    float from = 0.0f; // distance along the line
    float to = 0.0f;
};

// The "on" pieces of a line of `length`, starting `offset` into the pattern. An empty or solid
// pattern gives the single span [0, length]. Bounded: at most kMaxChartDashSpans pieces, then the
// rest of the line is dropped.
inline constexpr std::size_t kMaxChartDashSpans = 4096;
[[nodiscard]] std::vector<ChartDashSpan> dash_spans(float length, std::span<const float> pattern,
                                                    float offset = 0.0f);

// The on pieces of a polyline as polylines (a dash can turn corners).
[[nodiscard]] std::vector<std::vector<path::PointF>>
dash_polyline(std::span<const path::PointF> polyline, std::span<const float> pattern,
              float offset = 0.0f);

// An open stroke through `polyline` as a GPU path scene shape with the dash pattern attached.
[[nodiscard]] path::GpuPathShape chart_gpu_stroke(std::span<const path::PointF> polyline,
                                                  float width, path::Rgba8 color,
                                                  std::span<const float> dash_array);

} // namespace tessera::ui::chart
