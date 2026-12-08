// SPDX-License-Identifier: MIT
//
// Line and area charts of the options chart: one point per category, the area fill (solid or
// stepped gradient bands), the stroke with its curve, width, cap and dash pattern, and the markers.
// Animation of these types is still open (the tween has no line records yet), so they draw static.

#include "options_chart_internal.hpp"
#include "tessera/ui/chart/chart_curve.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace tessera::ui::chart::detail {
namespace {

using path::PathSegment;
using path::PointF;
using path::SegmentKind;

void append_polyline(path::Path& p, std::span<const PointF> points) {
    for (std::size_t i = 0; i < points.size(); ++i) {
        p.segments.push_back(
            {i == 0 ? SegmentKind::move_to : SegmentKind::line_to, points[i], {}, {}});
    }
}

path::PathShape line_shape(const ChartStrokeOptions& stroke, path::Rgba8 color,
                           std::span<const PathSegment> curve) {
    path::PathShape shape;
    path::StrokeStyle st;
    st.color = color;
    st.width = stroke.width;
    st.cap = stroke.cap;
    st.join = path::LineJoin::round;
    shape.paint.stroke = st;
    const std::vector<float> dash = chart_dash_pattern(stroke.dash_array);
    if (dash.empty()) {
        shape.path.segments.assign(curve.begin(), curve.end());
        return shape;
    }
    // The CPU path seam has no dash style: cut the flattened line into its on pieces.
    for (const std::vector<PointF>& poly : flatten_segments(curve)) {
        for (const std::vector<PointF>& piece : dash_polyline(poly, dash)) {
            if (piece.size() >= 2) {
                append_polyline(shape.path, piece);
            }
        }
    }
    return shape;
}

void append_area(std::vector<path::PathShape>& out, const ChartOptions& o, path::Rgba8 base,
                 std::span<const PointF> points, float baseline_y) {
    const std::vector<PathSegment> area = build_area_path(points, o.stroke.curve, baseline_y);
    if (area.empty()) {
        return;
    }
    if (o.fill.type != ChartFillType::Gradient) {
        path::PathShape shape = solid(with_opacity(base, o.fill.opacity.value_or(0.35f)));
        shape.path.segments = area;
        out.push_back(std::move(shape));
        return;
    }
    const float scale = o.fill.opacity.value_or(1.0f);
    ChartGradientSpec g;
    g.direction = o.fill.gradient.direction;
    g.from = with_opacity(base, o.fill.gradient.opacity_from * scale);
    g.to =
        with_opacity(o.fill.gradient.to_color.value_or(base), o.fill.gradient.opacity_to * scale);
    for (const std::vector<PointF>& poly : flatten_segments(area)) {
        for (ChartGradientBand& band : gradient_bands(poly, g)) {
            path::PathShape shape = solid(band.color);
            append_polyline(shape.path, band.polygon);
            shape.path.segments.push_back({SegmentKind::close, {}, {}, {}});
            out.push_back(std::move(shape));
        }
    }
}

} // namespace

void build_line_chart(OptionsChartScene& scene, const ChartSpec& spec,
                      const OptionsChartPalette& pal) {
    const ChartOptions& o = spec.options;
    const bool area = spec.type == ChartType::Area;
    std::size_t categories = o.xaxis.categories.size();
    Extent ext;
    for (const ChartSeriesSpec& s : spec.series) {
        categories = std::max(categories, s.data.size());
        for (const double v : s.data) {
            ext.add(v);
        }
    }
    const ChartNiceScale scale = chart_nice_scale(ext.lo, ext.hi, o.yaxis.tick_amount, area);
    const Domain d = make_domain(scale, o.yaxis.min, o.yaxis.max);
    scene.value_min = d.min;
    scene.value_max = d.max;
    scene.value_ticks = d.ticks;
    grid_and_axes(scene, spec, pal, true, false);
    scene.static_shapes = scene.shapes.size();
    scene.categories = categories;
    scene.baseline = pixel_of(0.0, d.min, d.max, scene.plot.bottom(), scene.plot.y);

    const auto n = static_cast<float>(std::max<std::size_t>(categories, 1));
    for (std::size_t s = 0; s < spec.series.size(); ++s) {
        std::vector<PointF> points;
        points.reserve(categories);
        for (std::size_t i = 0; i < categories; ++i) {
            const double v = i < spec.series[s].data.size()
                                 ? spec.series[s].data[i]
                                 : std::numeric_limits<double>::quiet_NaN();
            const float x = scene.plot.x + (static_cast<float>(i) + 0.5f) / n * scene.plot.width;
            const float y = std::isfinite(v)
                                ? pixel_of(v, d.min, d.max, scene.plot.bottom(), scene.plot.y)
                                : std::numeric_limits<float>::quiet_NaN();
            points.push_back({x, y});
        }
        const path::Rgba8 base = pal.series[s % pal.series.size()];
        if (area) {
            append_area(scene.shapes, o, base, points, scene.baseline);
        }
        if (o.stroke.width > 0.0f) {
            path::PathShape line =
                line_shape(o.stroke, base, build_curve_path(points, o.stroke.curve));
            if (!line.path.segments.empty()) {
                scene.shapes.push_back(std::move(line));
            }
        }
        if (o.markers.size > 0.0f) {
            path::PathShape glyphs = solid(base);
            for (const PointF& p : points) {
                if (std::isfinite(p.y)) {
                    append_marker(glyphs.path, o.markers.shape, p, o.markers.size);
                }
            }
            if (!glyphs.path.segments.empty()) {
                scene.shapes.push_back(std::move(glyphs));
            }
        }
        scene.line_points.push_back(std::move(points));
    }
}

} // namespace tessera::ui::chart::detail
