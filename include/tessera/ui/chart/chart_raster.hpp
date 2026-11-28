// SPDX-License-Identifier: MIT
//
// Shared pieces of the path-drawn chart components (Sparkline, Line; issue #184): the value to
// pixel map, the polyline builder, and the description of what a raster update changed. Normative
// contract: docs/specs/chart-line-v1.md.

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/ui/chart/chart_decimate.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>

namespace tessera::ui::chart {

namespace path = tessera::rendering::path;

// Hard bounds on one chart raster, enforced by the component constructors: 8192 x 4096 px and
// 16 MiB of RGBA8. A chart that wants more is a layer, not a retained texture.
inline constexpr std::uint32_t kMaxChartRasterWidth = 8192;
inline constexpr std::uint32_t kMaxChartRasterHeight = 4096;
inline constexpr std::uint64_t kMaxChartRasterBytes = 16ULL * 1024ULL * 1024ULL;

// Linear map from a value to a y pixel. Values outside [min, max] clamp to the edges (the chart
// node's rule, chart-node-v1.md section 2); a disabled domain maps to the middle so a flat series
// still draws somewhere determinate.
struct ChartYMap {
    float value_min = 0.0f;
    float value_max = 1.0f;
    float top = 0.0f;    // y of value_max
    float bottom = 1.0f; // y of value_min

    [[nodiscard]] float y(float value) const noexcept {
        if (!(value_max > value_min)) {
            return 0.5f * (top + bottom);
        }
        const float t = std::clamp((value - value_min) / (value_max - value_min), 0.0f, 1.0f);
        return bottom + (top - bottom) * t;
    }
};

// Rebuilds `out` as one open sub-path through `points`, x shifted by `x_shift` pixels. Reuses
// out's capacity, so it allocates nothing once the segment vector is reserved. A single point
// becomes a zero-length segment, which a round cap draws as a dot. No points leave `out` empty.
void build_polyline(std::span<const DecimatedPoint> points, double x_shift, const ChartYMap& map,
                    path::Path& out);

// Rebuilds `out` as the closed polygon between the polyline through `points` and the horizontal
// line at `baseline` (an area chart's fill). Fewer than two points leave `out` empty: one sample
// encloses no area.
void build_area_polygon(std::span<const DecimatedPoint> points, double x_shift,
                        const ChartYMap& map, float baseline, path::Path& out);

// A run of physical texture columns a raster update rewrote (x, width in texels; full height).
struct ChartColumnBand {
    std::uint32_t x = 0;
    std::uint32_t width = 0;
};

// What update() changed. The Line raster is a column ring, so a band that crosses the wrap point
// is two bands; `full` means every column was rewritten (first draw, reset, invalidation).
struct ChartRasterUpdate {
    bool changed = false;
    bool full = false;
    bool failed = false; // the rasterizer refused; the next update() redraws everything
    std::uint32_t band_count = 0;
    ChartColumnBand bands[2];
};

// Where the raster draws: up to two quads, left to right. `u0`/`u1` are texture coordinates in
// [0, 1] along x; a scrolled column ring is the oldest columns (right of the wrap) first.
struct ChartRasterQuad {
    float dst_x = 0.0f; // device pixels from the chart's left edge
    float dst_width = 0.0f;
    float u0 = 0.0f;
    float u1 = 0.0f;
};

struct ChartRasterQuads {
    std::uint32_t count = 0;
    ChartRasterQuad quads[2];
};

// `wrap` is the physical column the oldest visible column sits in (0 until the window scrolls).
[[nodiscard]] ChartRasterQuads make_chart_raster_quads(std::uint32_t width,
                                                       std::uint32_t wrap) noexcept;

} // namespace tessera::ui::chart
