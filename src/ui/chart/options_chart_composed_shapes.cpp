// SPDX-License-Identifier: MIT
//
// The shapes of a composed options chart: gridlines and axis rules for a set of axes, the areas
// (stacked ones fill between two lines), bars, lines and markers; and the tween records and
// animation frames built from the same geometry (docs/design/chart-axes-composition.md sections 3
// and 4).

#include "options_chart_composed.hpp"
#include "tessera/ui/chart/chart_curve.hpp"
#include "tessera/ui/chart/chart_gradient.hpp"
#include "tessera/ui/chart/chart_shape.hpp"
#include "tessera/ui/chart/options_chart_animation.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>

namespace tessera::ui::chart::detail {

using path::PointF;
using rendering::rhi::Rect;

namespace {

constexpr float kHoverGrowPx =
    2.0f; // the emphasis of a hovered bar or point, as options_chart_animation.cpp

void add_rect(path::Path& p, const Rect& r) {
    append_rounded_rect(p, r, {});
}

// A one-pixel rule across the plot at `at`, dashed when `pattern` is not empty.
void add_rule(path::Path& p, const Rect& plot, float at, bool horizontal,
              const std::vector<float>& pattern) {
    const float length = horizontal ? plot.width : plot.height;
    const float snapped = std::floor(at);
    for (const ChartDashSpan& span : dash_spans(length, pattern)) {
        const float w = span.to - span.from;
        add_rect(p, horizontal ? Rect{plot.x + span.from, snapped, w, 1.0f}
                               : Rect{snapped, plot.y + span.from, 1.0f, w});
    }
}

void append_polyline(path::Path& p, std::span<const PointF> points, bool close) {
    for (std::size_t i = 0; i < points.size(); ++i) {
        p.segments.push_back(
            {i == 0 ? path::SegmentKind::move_to : path::SegmentKind::line_to, points[i], {}, {}});
    }
    if (close) {
        p.segments.push_back({path::SegmentKind::close, {}, {}, {}});
    }
}

// The closed outlines of an area: each run of finite points between its curve and `lower` (the
// line of the series below, a baseline where that has a gap or none exists).
std::vector<std::vector<PointF>> area_polygons(std::span<const PointF> upper,
                                               const std::vector<PointF>* lower, float baseline_y,
                                               ChartCurve curve) {
    std::vector<std::vector<PointF>> out;
    std::size_t i = 0;
    while (i < upper.size()) {
        if (!std::isfinite(upper[i].y)) {
            ++i;
            continue;
        }
        std::size_t j = i;
        while (j < upper.size() && std::isfinite(upper[j].y)) {
            ++j;
        }
        if (j - i >= 2) {
            const std::span<const PointF> run = upper.subspan(i, j - i);
            std::vector<PointF> low;
            low.reserve(run.size());
            for (std::size_t k = i; k < j; ++k) {
                const bool have =
                    lower != nullptr && k < lower->size() && std::isfinite((*lower)[k].y);
                low.push_back({upper[k].x, have ? (*lower)[k].y : baseline_y});
            }
            const auto up_lines = flatten_segments(build_curve_path(run, curve));
            const auto low_lines = flatten_segments(build_curve_path(low, curve));
            if (!up_lines.empty() && !low_lines.empty()) {
                std::vector<PointF> polygon = up_lines.front();
                polygon.insert(polygon.end(), low_lines.front().rbegin(), low_lines.front().rend());
                out.push_back(std::move(polygon));
            }
        }
        i = j;
    }
    return out;
}

void append_area(std::vector<path::PathShape>& out, const ChartOptions& o, path::Rgba8 base,
                 float multiplier, const std::vector<std::vector<PointF>>& polygons) {
    for (const std::vector<PointF>& polygon : polygons) {
        if (o.fill.type != ChartFillType::Gradient) {
            path::PathShape shape =
                solid(with_opacity(base, o.fill.opacity.value_or(0.35f) * multiplier));
            append_polyline(shape.path, polygon, true);
            out.push_back(std::move(shape));
            continue;
        }
        const float scale = o.fill.opacity.value_or(1.0f) * multiplier;
        ChartGradientSpec g;
        g.direction = o.fill.gradient.direction;
        g.from = with_opacity(base, o.fill.gradient.opacity_from * scale);
        g.to = with_opacity(o.fill.gradient.to_color.value_or(base),
                            o.fill.gradient.opacity_to * scale);
        for (ChartGradientBand& band : gradient_bands(polygon, g)) {
            path::PathShape shape = solid(band.color);
            append_polyline(shape.path, band.polygon, true);
            out.push_back(std::move(shape));
        }
    }
}

path::Rgba8 bar_color(const ChartSpec& spec, const OptionsChartPalette& pal, std::size_t s,
                      std::size_t c) {
    const ChartSeriesSpec& series = spec.series[s];
    if (c < series.point_colors.size()) {
        return series.point_colors[c];
    }
    if (spec.options.bar.distributed) {
        return pal.series[c % pal.series.size()];
    }
    return composed_fill_color(spec, pal, s);
}

BarDraw bar_draw(const ChartSpec& spec, const OptionsChartPalette& pal, std::size_t s,
                 std::size_t c, const Rect& rect, float opacity) {
    BarDraw d;
    d.series = s;
    d.category = c;
    d.rect = rect;
    d.opacity = opacity * composed_fill_opacity(spec, s);
    d.color = bar_color(spec, pal, s, c);
    const path::Rgba8 plain = pal.series[s % pal.series.size()];
    d.has_color = d.color.r != plain.r || d.color.g != plain.g || d.color.b != plain.b ||
                  d.color.a != plain.a;
    return d;
}

} // namespace

path::Rgba8 composed_stroke_color(const ChartSpec&, const OptionsChartPalette& pal,
                                  std::size_t series) {
    return pal.series[series % pal.series.size()];
}

path::Rgba8 composed_fill_color(const ChartSpec& spec, const OptionsChartPalette& pal,
                                std::size_t series) {
    const auto& colors = spec.options.fill.colors;
    return colors.empty() ? pal.series[series % pal.series.size()] : colors[series % colors.size()];
}

float composed_fill_opacity(const ChartSpec& spec, std::size_t series) {
    const auto& opacities = spec.options.fill.opacities;
    return opacities.empty() ? 1.0f : opacities[series % opacities.size()];
}

path::Rgba8 composed_point_color(const ChartSpec& spec, const OptionsChartPalette& pal,
                                 std::size_t series, std::size_t category) {
    const ChartSeriesSpec& s = spec.series[series];
    if (category < s.point_colors.size()) {
        return s.point_colors[category];
    }
    if (spec.options.bar.distributed && chart_series_kind(spec, series) == ChartSeriesKind::Bar) {
        return pal.series[category % pal.series.size()];
    }
    return composed_stroke_color(spec, pal, series);
}

std::vector<path::PathShape> composed_grid_shapes(const ChartSpec& spec,
                                                  const OptionsChartPalette& pal,
                                                  const OptionsChartScene& scene,
                                                  std::span<const ChartAxis> axes) {
    std::vector<path::PathShape> out;
    if (axes.empty()) {
        return out;
    }
    const ChartOptions& o = spec.options;
    const Rect& p = scene.plot;
    const ChartAxis& axis = axes.front();
    const bool horizontal = scene.horizontal;
    const auto at = [&](double v) {
        const auto f = static_cast<float>(axis.fraction(v));
        return horizontal ? p.x + f * p.width : p.bottom() - f * p.height;
    };
    if (o.grid.show) {
        if (o.grid.row_stripes) {
            path::PathShape stripes = solid(with_opacity(pal.grid, 0.5f));
            for (std::size_t i = 0; i + 1 < axis.ticks.size(); i += 2) {
                if (!axis.contains(axis.ticks[i]) || !axis.contains(axis.ticks[i + 1])) {
                    continue;
                }
                const float a = at(axis.ticks[i]);
                const float b = at(axis.ticks[i + 1]);
                add_rect(stripes.path, horizontal
                                           ? Rect{std::min(a, b), p.y, std::fabs(b - a), p.height}
                                           : Rect{p.x, std::min(a, b), p.width, std::fabs(b - a)});
            }
            if (!stripes.path.segments.empty()) {
                out.push_back(std::move(stripes));
            }
        }
        const std::vector<float> dash = chart_dash_pattern(o.grid.stroke_dash_array);
        path::PathShape grid = solid(pal.grid);
        for (const double t : axis.ticks) {
            if (axis.contains(t)) { // a rescaling axis may hold ticks beyond its current domain
                add_rule(grid.path, p, at(t), !horizontal, dash);
            }
        }
        if (!grid.path.segments.empty()) {
            out.push_back(std::move(grid));
        }
    }
    path::PathShape rules = solid(pal.axis);
    const std::optional<std::size_t> left = horizontal ? std::nullopt : left_axis(spec);
    bool right = false;
    if (!horizontal) {
        for (std::size_t a = 0; a < scene.axes.size(); ++a) {
            right = right || (axis_on_right(spec, a) && chart_y_axis_options(spec, a).show);
        }
    }
    if (horizontal) {
        if (o.yaxis.show) {
            add_rule(rules.path, p, at(0.0), false, {}); // the value axis' zero line
        }
        if (o.xaxis.show) {
            add_rect(rules.path, {p.x, p.bottom() - 1.0f, p.width, 1.0f});
        }
    } else {
        if (left && chart_y_axis_options(spec, *left).show) {
            add_rect(rules.path, {p.x, p.y, 1.0f, p.height});
        }
        if (right) {
            add_rect(rules.path, {p.right() - 1.0f, p.y, 1.0f, p.height});
        }
        if (o.xaxis.show) {
            if (o.xaxis.opposite) {
                add_rect(rules.path, {p.x, p.y, p.width, 1.0f});
            } else {
                add_rule(rules.path, p, at(0.0), true, {});
            }
        }
    }
    if (!rules.path.segments.empty()) {
        out.push_back(std::move(rules));
    }
    return out;
}

ComposedGeometry composed_static_geometry(const ChartSpec& spec, const OptionsChartScene& scene) {
    const OptionsChartPalette pal = options_chart_palette(spec.options);
    ComposedGeometry g;
    g.bars.reserve(scene.bars.size());
    for (const ChartBarRect& b : scene.bars) {
        g.bars.push_back(bar_draw(spec, pal, b.series, b.category, b.rect, 1.0f));
    }
    g.points = scene.line_points;
    g.marker_radius.resize(g.points.size());
    for (std::size_t s = 0; s < g.points.size(); ++s) {
        g.marker_radius[s].assign(g.points[s].size(), spec.options.markers.size);
    }
    return g;
}

std::vector<path::PathShape> composed_content_shapes(const ChartSpec& spec,
                                                     const OptionsChartPalette& pal,
                                                     const OptionsChartScene& scene,
                                                     const ComposedGeometry& g) {
    const ChartOptions& o = spec.options;
    std::vector<path::PathShape> out;
    const std::size_t count = std::min(g.points.size(), spec.series.size());
    // Areas first, so bars and lines draw over them.
    for (std::size_t s = 0; s < count; ++s) {
        if (scene.series_kind[s] != ChartSeriesKind::Area) {
            continue;
        }
        const ChartAxis& axis = scene.axes[scene.series_axis[s]];
        const float baseline_y = composed_value_pixel(scene, axis, axis.baseline());
        const std::ptrdiff_t below = scene.series_below[s];
        const std::vector<PointF>* lower =
            below >= 0 && static_cast<std::size_t>(below) < g.points.size()
                ? &g.points[static_cast<std::size_t>(below)]
                : nullptr;
        append_area(out, o, composed_fill_color(spec, pal, s), composed_fill_opacity(spec, s),
                    area_polygons(g.points[s], lower, baseline_y, o.stroke.curve));
    }
    std::ranges::move(make_bar_shapes(spec, pal, scene, g.bars), std::back_inserter(out));
    for (std::size_t s = 0; s < count; ++s) {
        if (scene.series_kind[s] == ChartSeriesKind::Bar) {
            continue;
        }
        if (o.stroke.width > 0.0f) {
            path::PathShape line = make_line_shape(o.stroke, composed_stroke_color(spec, pal, s),
                                                   build_curve_path(g.points[s], o.stroke.curve));
            if (!line.path.segments.empty()) {
                out.push_back(std::move(line));
            }
        }
        std::vector<std::pair<path::Rgba8, path::PathShape>> glyphs;
        for (std::size_t c = 0; c < g.points[s].size(); ++c) {
            const float radius = c < g.marker_radius[s].size() ? g.marker_radius[s][c] : 0.0f;
            if (!(radius > 0.0f) || !std::isfinite(g.points[s][c].y)) {
                continue;
            }
            const path::Rgba8 color = composed_point_color(spec, pal, s, c);
            auto it = std::ranges::find_if(glyphs, [&](const auto& e) {
                return e.first.r == color.r && e.first.g == color.g && e.first.b == color.b &&
                       e.first.a == color.a;
            });
            if (it == glyphs.end()) {
                glyphs.emplace_back(color, solid(color));
                it = std::prev(glyphs.end());
            }
            append_marker(it->second.path, o.markers.shape, g.points[s][c], radius);
        }
        for (auto& entry : glyphs) {
            out.push_back(std::move(entry.second));
        }
    }
    return out;
}

std::vector<ChartTweenRecord> composed_records(const ChartSpec& spec,
                                               const OptionsChartScene& scene) {
    std::vector<ChartTweenRecord> out;
    for (const ChartBarRect& bar : scene.bars) {
        ChartTweenRecord r;
        r.key = options_chart_key(bar.series, bar.category);
        r.rect = bar.rect;
        out.push_back(r);
    }
    for (std::size_t s = 0; s < scene.line_points.size(); ++s) {
        for (std::size_t c = 0; c < scene.line_points[s].size(); ++c) {
            const PointF p = scene.line_points[s][c];
            if (!std::isfinite(p.y)) {
                continue;
            }
            ChartTweenRecord r;
            r.key = options_chart_key(s, c);
            r.center = p;
            r.y = p.y;
            r.radius = spec.options.markers.size;
            out.push_back(r);
        }
    }
    return out;
}

ChartTweenBaseline composed_baseline(const OptionsChartScene& scene) {
    return {scene.horizontal ? ChartGrowAxis::Horizontal : ChartGrowAxis::Vertical, scene.baseline};
}

std::vector<path::PathShape> composed_animated_shapes(const ChartSpec& spec,
                                                      const OptionsChartScene& scene,
                                                      std::span<const ChartTweenRecord> records,
                                                      std::span<const ChartAxis> axes) {
    const OptionsChartPalette pal = options_chart_palette(spec.options);
    std::vector<path::PathShape> out = composed_grid_shapes(
        spec, pal, scene, axes.empty() ? std::span<const ChartAxis>(scene.axes) : axes);
    if (spec.series.empty() || pal.series.empty()) {
        return out;
    }
    ComposedGeometry g;
    g.points.assign(spec.series.size(), std::vector<PointF>{});
    g.marker_radius.assign(spec.series.size(), std::vector<float>{});
    const float nan = std::numeric_limits<float>::quiet_NaN();
    for (std::size_t s = 0; s < spec.series.size(); ++s) {
        if (scene.series_kind[s] != ChartSeriesKind::Bar) {
            g.points[s].assign(scene.categories, {0.0f, nan});
            g.marker_radius[s].assign(scene.categories, 0.0f);
        }
    }
    for (const ChartTweenRecord& rec : records) {
        const auto slot = options_chart_series_slot(spec, rec.key / kOptionsChartKeyStride);
        if (!slot) { // a hidden series' leaving items are not drawn
            continue;
        }
        const std::size_t c = rec.key % kOptionsChartKeyStride;
        if (scene.series_kind[*slot] == ChartSeriesKind::Bar) {
            const float grow = kHoverGrowPx * rec.emphasis;
            g.bars.push_back(bar_draw(spec, pal, *slot, c,
                                      {rec.rect.x - grow, rec.rect.y - grow,
                                       rec.rect.width + 2.0f * grow, rec.rect.height + 2.0f * grow},
                                      rec.opacity));
            continue;
        }
        if (c >= g.points[*slot].size()) {
            g.points[*slot].resize(c + 1, {0.0f, nan});
            g.marker_radius[*slot].resize(c + 1, 0.0f);
        }
        if (rec.opacity > 0.0f) {
            g.points[*slot][c] = {rec.center.x, rec.y};
            g.marker_radius[*slot][c] = rec.radius + kHoverGrowPx * rec.emphasis;
        }
    }
    for (path::PathShape& shape : composed_content_shapes(spec, pal, scene, g)) {
        out.push_back(std::move(shape));
    }
    return out;
}

} // namespace tessera::ui::chart::detail
