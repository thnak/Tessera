// SPDX-License-Identifier: MIT
//
// Path drawing of the polar chart group (docs/design/chart-polar.md): the shapes of a PolarLayout
// (or of its animated marks) for OptionsChartRaster's path seam, as PathShapes. Solid, stepped
// gradient (chart_gradient.hpp) and hatch pattern (chart_pattern.hpp) fills, rounded arc caps,
// hover emphasis and the keyboard focus outline. Pure: no rasterizer, no clock.
//
// PolarShapes keeps its shapes and their segment storage between frames, so redrawing a solid
// chart allocates nothing once the pool has grown to the chart's size; gradient and pattern fills
// build temporary geometry per redraw.

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/ui/chart/chart_polar.hpp"
#include "tessera/ui/chart/options_chart.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace tessera::ui::chart {

// Appends the cubic segments of the circle arc a0 to a1 (radians, either direction) of radius r
// about `center`; the path's current point must be the arc's start. At most a quarter turn per
// segment. Nothing for a non-positive radius or an empty sweep.
void append_arc(path::Path& out, path::PointF center, float r, float a0, float a1);

// One closed ring segment (a sector when r_in is 0) as a sub-path: a full turn is a disc or an
// even-odd ring. `rounded` caps both ends with a half circle of the ring's thickness whose tip sits
// at the angle; it is ignored when the segment is shorter than its thickness. Nothing for an empty
// sweep. Sets the path's fill rule.
void append_ring_segment(path::Path& out, path::PointF center, float r_in, float r_out, float a0,
                         float a1, bool rounded);

// The segment as a polygon (arcs cut into chords), for gradient bands.
[[nodiscard]] std::vector<path::PointF> ring_segment_polygon(const ChartSector& sector);

// A reusable list of shapes: next() hands out a cleared shape, keeping the capacity of the
// segment vector of one that was used before.
class PolarShapes {
public:
    void reset() noexcept {
        used_ = 0;
    }
    path::PathShape& next();
    void drop_last() noexcept {
        if (used_ > 0) {
            --used_;
        }
    }
    [[nodiscard]] std::span<const path::PathShape> shapes() const noexcept {
        return {pool_.data(), used_};
    }
    [[nodiscard]] std::size_t size() const noexcept {
        return used_;
    }

private:
    std::vector<path::PathShape> pool_;
    std::size_t used_ = 0;
};

// The colour of a mark before opacity: a gauge threshold colour, else the palette colour of its
// point (point-coloured types) or series.
[[nodiscard]] path::Rgba8 polar_mark_color(const ChartSpec& spec, const OptionsChartPalette& pal,
                                           const PolarMark& mark) noexcept;
[[nodiscard]] path::Rgba8 polar_focus_color(const ChartSpec& spec) noexcept;

// Rebuilds `out` for one frame: tracks and grid, then `marks` (the layout's marks, or the output of
// apply_polar_records), then the focus outline of mark `focus`. `scale` is the device scale.
void build_polar_shapes(PolarShapes& out, const ChartSpec& spec, const OptionsChartPalette& pal,
                        const PolarLayout& layout, std::span<const PolarMark> marks,
                        std::optional<std::size_t> focus, float scale);

} // namespace tessera::ui::chart
