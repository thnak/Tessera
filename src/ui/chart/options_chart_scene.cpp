// SPDX-License-Identifier: MIT

#include "options_chart_composed.hpp"
#include "options_chart_internal.hpp"
#include "tessera/ui/chart/chart_annotation_layout.hpp"
#include "tessera/ui/chart/chart_scale.hpp"
#include "tessera/ui/chart/options_chart.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace tessera::ui::chart {
namespace detail {

using rendering::rhi::Rect;

Domain make_domain(const ChartNiceScale& scale, std::optional<double> lo,
                   std::optional<double> hi) {
    Domain d;
    d.min = lo.value_or(scale.min);
    d.max = hi.value_or(scale.max);
    if (!(d.max > d.min)) {
        d.min = scale.min;
        d.max = scale.max;
    }
    const double eps = (d.max - d.min) * 1e-9;
    for (const double t : chart_nice_ticks(scale)) {
        if (t >= d.min - eps && t <= d.max + eps) {
            d.ticks.push_back(t);
        }
    }
    return d;
}

float pixel_of(double v, double lo, double hi, float from, float to) {
    const double t = (std::clamp(v, lo, hi) - lo) / (hi - lo);
    return from + static_cast<float>(t) * (to - from);
}

namespace {

void add_rect(path::Path& p, const Rect& r) {
    append_rounded_rect(p, r, {});
}

// A one-pixel rule at a pixel position, snapped so it is crisp; dashed along its length when the
// pattern is not empty (the dash pieces are rectangles, since the CPU path seam has no dash style).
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

} // namespace

void grid_and_axes(OptionsChartScene& scene, const ChartSpec& spec, const OptionsChartPalette& pal,
                   bool value_vertical, bool numeric_x) {
    const Rect& p = scene.plot;
    if (spec.options.grid.show) {
        const std::vector<float> dash = chart_dash_pattern(spec.options.grid.stroke_dash_array);
        if (spec.options.grid.row_stripes) {
            path::PathShape stripes = solid(with_opacity(pal.grid, 0.5f));
            for (std::size_t i = 0; i + 1 < scene.value_ticks.size(); i += 2) {
                const double a = scene.value_ticks[i];
                const double b = scene.value_ticks[i + 1];
                if (value_vertical) {
                    const float y1 = pixel_of(a, scene.value_min, scene.value_max, p.bottom(), p.y);
                    const float y0 = pixel_of(b, scene.value_min, scene.value_max, p.bottom(), p.y);
                    add_rect(stripes.path, {p.x, y0, p.width, y1 - y0});
                } else {
                    const float x0 = pixel_of(a, scene.value_min, scene.value_max, p.x, p.right());
                    const float x1 = pixel_of(b, scene.value_min, scene.value_max, p.x, p.right());
                    add_rect(stripes.path, {x0, p.y, x1 - x0, p.height});
                }
            }
            if (!stripes.path.segments.empty()) {
                scene.shapes.push_back(std::move(stripes));
            }
        }
        path::PathShape grid = solid(pal.grid);
        for (const double t : scene.value_ticks) {
            if (value_vertical) {
                add_rule(grid.path, p,
                         pixel_of(t, scene.value_min, scene.value_max, p.bottom(), p.y), true,
                         dash);
            } else {
                add_rule(grid.path, p,
                         pixel_of(t, scene.value_min, scene.value_max, p.x, p.right()), false,
                         dash);
            }
        }
        if (numeric_x) {
            for (const double t : scene.x_ticks) {
                add_rule(grid.path, p, pixel_of(t, scene.x_min, scene.x_max, p.x, p.right()), false,
                         dash);
            }
        }
        if (!grid.path.segments.empty()) {
            scene.shapes.push_back(std::move(grid));
        }
    }
    path::PathShape axes = solid(pal.axis);
    if (numeric_x) {
        // Scatter and bubble: the axes are the plot's left and bottom edges.
        if (spec.options.yaxis.show) {
            add_rect(axes.path, {p.x, p.y, 1.0f, p.height});
        }
        if (spec.options.xaxis.show) {
            add_rect(axes.path, {p.x, p.bottom() - 1.0f, p.width, 1.0f});
        }
    } else if (value_vertical) {
        if (spec.options.yaxis.show) {
            add_rect(axes.path, {p.x, p.y, 1.0f, p.height});
        }
        if (spec.options.xaxis.show) {
            add_rule(axes.path, p, pixel_of(0.0, scene.value_min, scene.value_max, p.bottom(), p.y),
                     true, {});
        }
    } else {
        if (spec.options.yaxis.show) {
            add_rule(axes.path, p, pixel_of(0.0, scene.value_min, scene.value_max, p.x, p.right()),
                     false, {});
        }
        if (spec.options.xaxis.show) {
            add_rect(axes.path, {p.x, p.bottom() - 1.0f, p.width, 1.0f});
        }
    }
    if (!axes.path.segments.empty()) {
        scene.shapes.push_back(std::move(axes));
    }
}

} // namespace detail

namespace {

using detail::Domain;
using detail::Extent;
using detail::make_domain;
using detail::pixel_of;

void build_bars(OptionsChartScene& scene, const ChartSpec& spec, const OptionsChartPalette& pal) {
    const ChartOptions& o = spec.options;
    std::size_t categories = o.xaxis.categories.size();
    for (const ChartSeriesSpec& s : spec.series) {
        categories = std::max(categories, s.data.size());
    }
    const std::size_t count = spec.series.size();
    std::vector<double> values(count * categories, std::numeric_limits<double>::quiet_NaN());
    for (std::size_t s = 0; s < count; ++s) {
        std::ranges::copy(spec.series[s].data,
                          values.begin() + static_cast<std::ptrdiff_t>(s * categories));
    }
    const bool full = o.bar.stacked && o.bar.stack_type == ChartStackType::Full;
    Extent ext;
    ext.add(0.0);
    if (full) {
        for (const double v : values) {
            if (std::isfinite(v) && v < 0.0) {
                ext.add(-1.0);
            }
        }
        ext.add(1.0);
    } else if (o.bar.stacked) {
        for (std::size_t c = 0; c < categories; ++c) {
            double pos = 0.0;
            double neg = 0.0;
            for (std::size_t s = 0; s < count; ++s) {
                const double v = values[s * categories + c];
                if (std::isfinite(v)) {
                    (v >= 0.0 ? pos : neg) += v;
                }
            }
            ext.add(pos);
            ext.add(neg);
        }
    } else {
        for (const double v : values) {
            ext.add(v);
        }
    }
    const ChartNiceScale scale = chart_nice_scale(ext.lo, ext.hi, o.yaxis.tick_amount, true);
    const Domain d = full ? make_domain(scale, std::nullopt, std::nullopt)
                          : make_domain(scale, o.yaxis.min, o.yaxis.max);
    scene.value_min = d.min;
    scene.value_max = d.max;
    scene.value_ticks = d.ticks;
    const bool vertical = !o.bar.horizontal;
    detail::grid_and_axes(scene, spec, pal, vertical, false);
    scene.static_shapes = scene.shapes.size();
    scene.categories = categories;
    scene.horizontal = !vertical;
    scene.baseline = vertical ? pixel_of(0.0, d.min, d.max, scene.plot.bottom(), scene.plot.y)
                              : pixel_of(0.0, d.min, d.max, scene.plot.x, scene.plot.right());

    ChartBarLayoutInput in;
    in.plot = scene.plot;
    in.categories = categories;
    in.series = count;
    in.values = values;
    in.mode = full ? ChartBarMode::Stacked100
                   : (o.bar.stacked ? ChartBarMode::Stacked : ChartBarMode::Grouped);
    in.orientation = vertical ? ChartBarOrientation::Vertical : ChartBarOrientation::Horizontal;
    in.value_min = d.min;
    in.value_max = d.max;
    in.category_padding = 1.0f - o.bar.column_width / 100.0f;
    in.group_gap = o.bar.group_gap;
    scene.bars = layout_bars(in);

    std::vector<detail::BarDraw> draws;
    draws.reserve(scene.bars.size());
    for (const ChartBarRect& bar : scene.bars) {
        draws.push_back({bar.series, bar.category, bar.rect, 1.0f});
    }
    for (path::PathShape& shape : detail::make_bar_shapes(spec, pal, scene, draws)) {
        scene.shapes.push_back(std::move(shape));
    }
}

void build_scatter(OptionsChartScene& scene, const ChartSpec& spec,
                   const OptionsChartPalette& pal) {
    const ChartOptions& o = spec.options;
    const bool bubble = spec.type == ChartType::Bubble;
    Extent xs;
    Extent ys;
    Extent zs;
    for (const ChartSeriesSpec& s : spec.series) {
        for (const ChartScatterPoint& pt : s.points) {
            if (std::isfinite(pt.x) && std::isfinite(pt.y)) {
                xs.add(pt.x);
                ys.add(pt.y);
                if (bubble) {
                    zs.add(pt.z);
                }
            }
        }
    }
    const Domain dx = make_domain(chart_nice_scale(xs.lo, xs.hi, o.xaxis.tick_amount, false),
                                  o.xaxis.min, o.xaxis.max);
    const Domain dy = make_domain(chart_nice_scale(ys.lo, ys.hi, o.yaxis.tick_amount, false),
                                  o.yaxis.min, o.yaxis.max);
    scene.x_min = dx.min;
    scene.x_max = dx.max;
    scene.x_ticks = dx.ticks;
    scene.value_min = dy.min;
    scene.value_max = dy.max;
    scene.value_ticks = dy.ticks;
    detail::grid_and_axes(scene, spec, pal, true, true);
    scene.static_shapes = scene.shapes.size();
    scene.baseline = scene.plot.bottom();

    for (std::size_t s = 0; s < spec.series.size(); ++s) {
        std::vector<ChartScatterPoint> points = spec.series[s].points;
        if (!bubble) {
            for (ChartScatterPoint& pt : points) {
                pt.z = std::numeric_limits<double>::quiet_NaN();
            }
        }
        ChartScatterLayoutInput in;
        in.plot = scene.plot;
        in.x_min = dx.min;
        in.x_max = dx.max;
        in.y_min = dy.min;
        in.y_max = dy.max;
        in.min_radius = bubble ? 6.0f : 4.0f;
        in.max_radius =
            std::max(in.min_radius, std::min(scene.plot.width, scene.plot.height) / 6.0f);
        if (bubble && !zs.empty()) {
            in.size_min = zs.lo;
            in.size_max = zs.hi;
        }
        in.points = points;
        path::PathShape shape = detail::solid(detail::mark_color(spec, pal, s));
        for (const ChartScatterMark& mark : layout_scatter(in)) {
            detail::append_mark(shape.path, spec, mark.center, mark.radius);
            ChartScatterMark stored = mark;
            scene.marks.push_back(stored);
            scene.mark_series.push_back(s);
        }
        if (!shape.path.segments.empty()) {
            scene.shapes.push_back(std::move(shape));
        }
    }
}

} // namespace

OptionsChartPalette options_chart_palette(const ChartOptions& options) {
    const bool dark = options.theme.mode == ChartThemeMode::Dark;
    OptionsChartPalette p;
    if (!options.colors.empty()) {
        p.series = options.colors;
    } else if (dark) {
        p.series = {{96, 165, 250, 255},  {74, 222, 128, 255},  {251, 191, 36, 255},
                    {248, 113, 113, 255}, {167, 139, 250, 255}, {34, 211, 238, 255}};
    } else {
        p.series = {{37, 99, 235, 255}, {22, 163, 74, 255},  {217, 119, 6, 255},
                    {220, 38, 38, 255}, {124, 58, 237, 255}, {8, 145, 178, 255}};
    }
    if (options.theme.monochrome.enabled && options.colors.empty()) {
        p.series = chart_monochrome_ramp(options.theme.monochrome, p.series.front());
    }
    p.grid = dark ? path::Rgba8{226, 232, 240, 38} : path::Rgba8{15, 23, 42, 34};
    p.axis = dark ? path::Rgba8{226, 232, 240, 150} : path::Rgba8{15, 23, 42, 140};
    return p;
}

namespace {

OptionsChartScene build_in_plot(const ChartSpec& spec, const rendering::rhi::Rect& plot,
                                const OptionsChartPalette& pal) {
    OptionsChartScene scene;
    scene.plot = plot;
    if (chart_is_composed(spec)) {
        detail::build_composed_chart(scene, spec, pal);
    } else if (spec.type == ChartType::Bar) {
        build_bars(scene, spec, pal);
    } else if (spec.type == ChartType::Line || spec.type == ChartType::Area) {
        detail::build_line_chart(scene, spec, pal);
    } else {
        build_scatter(scene, spec, pal);
    }
    layout_chart_annotation_geometry(scene, spec, pal);
    return scene;
}

} // namespace

OptionsChartScene build_options_chart_scene(const ChartSpec& spec, std::uint32_t width,
                                            std::uint32_t height, const ChartTextContext* text) {
    OptionsChartScene scene;
    const float inset = kOptionsChartInset;
    const auto w = static_cast<float>(width);
    const auto h = static_cast<float>(height);
    const bool drawable = spec.type == ChartType::Bar || spec.type == ChartType::Scatter ||
                          spec.type == ChartType::Bubble || spec.type == ChartType::Line ||
                          spec.type == ChartType::Area;
    if (!drawable || has_chart_errors(validate_chart_options(spec)) || w <= 2.0f * inset + 2.0f ||
        h <= 2.0f * inset + 2.0f) {
        return scene;
    }
    const OptionsChartPalette pal = options_chart_palette(spec.options);
    scene = build_in_plot(spec, {inset, inset, w - 2.0f * inset, h - 2.0f * inset}, pal);
    if (text != nullptr && text->backend != nullptr) {
        // The tick labels follow from the scale, which does not depend on the plot size: lay the
        // text out against this first scene, then build again inside the plot it leaves.
        const ChartSpec layout_spec =
            scene.composed ? detail::composed_layout_spec(spec) : ChartSpec{};
        ChartTextLayout layout = layout_chart_text(
            scene.composed ? layout_spec : spec, detail::chart_text_axes(spec, scene, *text), *text,
            detail::text_palette(spec.options, pal), width, height);
        if (layout.plot.width > 0.0f) {
            scene = build_in_plot(spec, layout.plot, pal);
            scene.text = std::move(layout);
            if (scene.composed) {
                detail::composed_text_post_layout(scene, spec, pal, *text, width, height);
            }
            detail::add_text_overlays(scene, spec, pal, *text, width, height);
        }
    }
    layout_chart_annotation_text(scene, spec, text != nullptr ? *text : ChartTextContext{});
    return scene;
}

} // namespace tessera::ui::chart
