// SPDX-License-Identifier: MIT
//
// Pie and Donut geometry (issue #1076, docs/specs/chart-node-v1.md section 11 "Arc"): slice angles
// from values, one closed PathShape path per slice built from cubic quarter arcs, and a slice hit
// test. A pie is a donut with a zero inner radius. Pure geometry: no texture, rasterizer or scene.

#pragma once

#include "tessera/rendering/path/path_model.hpp"

#include <cstddef>
#include <optional>
#include <span>

namespace tessera::ui::chart {

namespace path = tessera::rendering::path;

inline constexpr float kPieTwoPi = 6.28318530717958647692f;

struct PieGeometry {
    path::PointF center;
    float outer_radius = 1.0f;
    float inner_radius = 0.0f;                    // 0 draws a pie; clamped below outer_radius
    float start_angle = -1.57079632679489661923f; // radians, screen space (y down): 12 o'clock
    float gap = 0.0f;                             // radians trimmed from each side of a slice
    bool clockwise = true;
};

// One slice. [start, end] is the drawn sweep (gap applied); [raw_start, raw_end] is the share of
// the circle the value owns, which the hit test uses so a gap is not a dead zone. Angles run in
// the geometry's direction, so end >= start when clockwise and end <= start otherwise.
struct PieSlice {
    float fraction = 0.0f;
    float start = 0.0f;
    float end = 0.0f;
    float raw_start = 0.0f;
    float raw_end = 0.0f;
};

// Fills out[i] for each value (min of the two sizes) and returns the count written. Negative,
// NaN and infinite values count as zero. All zero gives zero-sweep slices at start_angle. A lone
// non-zero slice is the full circle and ignores the gap.
std::size_t compute_pie_slices(std::span<const float> values, const PieGeometry& geometry,
                               std::span<PieSlice> out) noexcept;

// Rebuilds `out` as the closed outline of `slice`: a sector for a pie, a ring segment for a donut
// (even-odd fill; a full-circle donut is two circles). A zero-sweep slice leaves `out` empty.
// Reuses out's capacity.
void build_pie_slice_path(const PieGeometry& geometry, const PieSlice& slice, path::Path& out);

// The slice under `point`, or nothing when it is in the hole or outside the ring. Zero-sweep
// slices are never hit.
[[nodiscard]] std::optional<std::size_t> pie_slice_at(const PieGeometry& geometry,
                                                      std::span<const PieSlice> slices,
                                                      path::PointF point) noexcept;

} // namespace tessera::ui::chart
