// SPDX-License-Identifier: MIT
//
// The scene of a composed (mixed) options chart: the value axes, the bars of the column series
// (grouped, or stacked per axis), the points of the line and area series (stacked areas included)
// and the hover targets. docs/design/chart-axes-composition.md sections 1 to 3.

#include "options_chart_composed.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace tessera::ui::chart::detail {

using rendering::rhi::Rect;

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

double value_of(const ChartSpec& spec, std::size_t s, std::size_t c) noexcept {
    const auto& data = spec.series[s].data;
    return c < data.size() ? data[c] : kNaN;
}

struct Plan {
    std::size_t series = 0;
    std::size_t axes = 1;
    std::size_t categories = 0;
    bool horizontal = false;
    bool place_on = false; // tick placement On: points span the plot edge to edge
    bool full_bars = false;
    bool full_areas = false;
    std::vector<ChartSeriesKind> kind;
    std::vector<std::size_t> axis;
    std::vector<std::ptrdiff_t> below;
    // Stacked areas: the cumulative value at each category; NaN where the series has a gap.
    std::vector<std::vector<double>> area_top;
    std::vector<std::vector<std::size_t>> bar_groups; // series of each stack, or one series each
};

Plan make_plan(const ChartSpec& spec) {
    const ChartOptions& o = spec.options;
    Plan p;
    p.series = spec.series.size();
    p.categories = o.xaxis.categories.size();
    bool all_bars = p.series > 0;
    bool any_bar = false;
    for (std::size_t s = 0; s < p.series; ++s) {
        p.categories = std::max(p.categories, spec.series[s].data.size());
        const ChartSeriesKind k = chart_series_kind(spec, s);
        p.kind.push_back(k);
        all_bars = all_bars && k == ChartSeriesKind::Bar;
        any_bar = any_bar || k == ChartSeriesKind::Bar;
    }
    p.horizontal = o.bar.horizontal && all_bars;
    p.place_on = o.xaxis.tick_placement == ChartTickPlacement::On && !any_bar;
    p.axes = p.horizontal ? 1 : chart_axis_count(spec);
    for (std::size_t s = 0; s < p.series; ++s) {
        p.axis.push_back(p.horizontal ? 0 : chart_series_axis(spec, s));
    }
    p.full_bars = o.bar.stacked && o.bar.stack_type == ChartStackType::Full;
    p.full_areas = o.area_stacked && o.bar.stack_type == ChartStackType::Full;
    // Bar stacks: one per axis when stacked, else every series is its own group.
    for (std::size_t a = 0; a < p.axes; ++a) {
        for (std::size_t s = 0; s < p.series; ++s) {
            if (p.kind[s] != ChartSeriesKind::Bar || p.axis[s] != a) {
                continue;
            }
            if (o.bar.stacked && !p.bar_groups.empty() &&
                p.axis[p.bar_groups.back().front()] == a) {
                p.bar_groups.back().push_back(s);
            } else {
                p.bar_groups.push_back({s});
            }
        }
    }
    // Stacked areas: cumulative sums per axis in series order.
    p.below.assign(p.series, -1);
    p.area_top.assign(p.series, {});
    if (o.area_stacked) {
        for (std::size_t a = 0; a < p.axes; ++a) {
            std::ptrdiff_t prev = -1;
            std::vector<double> run(p.categories, 0.0);
            std::vector<double> total(p.categories, 0.0);
            for (std::size_t s = 0; s < p.series; ++s) {
                if (p.kind[s] == ChartSeriesKind::Area && p.axis[s] == a) {
                    for (std::size_t c = 0; c < p.categories; ++c) {
                        const double v = value_of(spec, s, c);
                        total[c] += (std::isfinite(v) && v > 0.0) ? v : 0.0;
                    }
                }
            }
            for (std::size_t s = 0; s < p.series; ++s) {
                if (p.kind[s] != ChartSeriesKind::Area || p.axis[s] != a) {
                    continue;
                }
                p.below[s] = prev;
                p.area_top[s].assign(p.categories, kNaN);
                for (std::size_t c = 0; c < p.categories; ++c) {
                    const double v = value_of(spec, s, c);
                    const double add = (std::isfinite(v) && v > 0.0) ? v : 0.0;
                    run[c] += add;
                    if (std::isfinite(v)) {
                        p.area_top[s][c] =
                            p.full_areas ? (total[c] > 0.0 ? run[c] / total[c] : 0.0) : run[c];
                    }
                }
                prev = static_cast<std::ptrdiff_t>(s);
            }
        }
    }
    return p;
}

// The extent of the values axis `a` has to show, and whether a 100% stack fixes its domain.
struct AxisData {
    Extent ext;
    bool bars_or_areas = false;
    bool full = false;
    bool negative_full = false;
};

AxisData axis_data(const ChartSpec& spec, const Plan& p, std::size_t a, bool log) {
    const ChartOptions& o = spec.options;
    AxisData d;
    const auto take = [&](double v) {
        if (log ? (std::isfinite(v) && v > 0.0) : std::isfinite(v)) {
            d.ext.add(v);
        }
    };
    for (const std::vector<std::size_t>& group : p.bar_groups) {
        if (p.axis[group.front()] != a) {
            continue;
        }
        d.bars_or_areas = true;
        if (p.full_bars) {
            d.full = true;
            for (const std::size_t s : group) {
                for (std::size_t c = 0; c < p.categories; ++c) {
                    const double v = value_of(spec, s, c);
                    d.negative_full = d.negative_full || (std::isfinite(v) && v < 0.0);
                }
            }
        } else if (o.bar.stacked) {
            for (std::size_t c = 0; c < p.categories; ++c) {
                double pos = 0.0;
                double neg = 0.0;
                for (const std::size_t s : group) {
                    const double v = value_of(spec, s, c);
                    if (std::isfinite(v) && (!log || v > 0.0)) {
                        (v >= 0.0 ? pos : neg) += v;
                    }
                }
                take(pos);
                take(neg);
            }
        } else {
            for (std::size_t c = 0; c < p.categories; ++c) {
                take(value_of(spec, group.front(), c));
            }
        }
    }
    for (std::size_t s = 0; s < p.series; ++s) {
        if (p.axis[s] != a || p.kind[s] == ChartSeriesKind::Bar) {
            continue;
        }
        const bool area = p.kind[s] == ChartSeriesKind::Area;
        d.bars_or_areas = d.bars_or_areas || area;
        if (area && o.area_stacked) {
            d.full = d.full || p.full_areas;
            for (const double v : p.area_top[s]) {
                take(v);
            }
        } else {
            for (std::size_t c = 0; c < p.categories; ++c) {
                take(value_of(spec, s, c));
            }
        }
    }
    return d;
}

ChartAxis make_axis_for(const ChartSpec& spec, const Plan& p, std::size_t a) {
    const ChartYAxisOptions& y = chart_y_axis_options(spec, a);
    bool log = y.scale == ChartAxisScale::Log;
    AxisData d = axis_data(spec, p, a, log);
    if (d.full) { // a 100% stack is drawn on a linear 0..1 (or -1..1) axis
        log = false;
        d = axis_data(spec, p, a, false);
        d.ext = {};
        d.ext.add(d.negative_full ? -1.0 : 0.0);
        d.ext.add(1.0);
    }
    ChartAxisInput in;
    in.scale = log ? ChartAxisScale::Log : ChartAxisScale::Linear;
    in.log_base = y.log_base;
    in.reversed = y.reversed;
    in.tick_amount = y.tick_amount;
    in.include_zero = d.bars_or_areas && !log;
    if (!d.full) {
        in.min = y.min;
        in.max = y.max;
    }
    return make_chart_axis(d.ext.lo, d.ext.hi, in);
}

float pixel(const OptionsChartScene& scene, const ChartAxis& axis, double v) noexcept {
    const double f = axis.fraction(v);
    return scene.horizontal ? scene.plot.x + static_cast<float>(f) * scene.plot.width
                            : scene.plot.bottom() - static_cast<float>(f) * scene.plot.height;
}

void build_bars(OptionsChartScene& scene, const ChartSpec& spec, const Plan& p) {
    const ChartOptions& o = spec.options;
    const Rect& plot = scene.plot;
    const float extent = p.horizontal ? plot.height : plot.width;
    const float origin = p.horizontal ? plot.y : plot.x;
    const auto groups = static_cast<float>(p.bar_groups.size());
    if (p.bar_groups.empty() || p.categories == 0) {
        return;
    }
    const float band = extent / static_cast<float>(p.categories);
    const float padding = std::clamp(1.0f - o.bar.column_width / 100.0f, 0.0f, 0.95f);
    const float usable = band * (1.0f - padding);
    const float slot = usable / groups;
    const float gap = std::clamp(o.bar.group_gap, 0.0f, 0.95f);
    const float bar_w = slot * (1.0f - ((!o.bar.stacked || p.bar_groups.size() > 1) ? gap : 0.0f));
    for (std::size_t c = 0; c < p.categories; ++c) {
        const double bf = (static_cast<double>(c) + 0.5) / static_cast<double>(p.categories);
        const float centre = origin + static_cast<float>(o.xaxis.reversed ? 1.0 - bf : bf) * extent;
        for (std::size_t g = 0; g < p.bar_groups.size(); ++g) {
            const std::vector<std::size_t>& group = p.bar_groups[g];
            const ChartAxis& axis = scene.axes[p.axis[group.front()]];
            const float start =
                centre - usable * 0.5f + slot * static_cast<float>(g) + (slot - bar_w) * 0.5f;
            double total = 0.0;
            if (p.full_bars) {
                for (const std::size_t s : group) {
                    const double v = value_of(spec, s, c);
                    total += std::isfinite(v) ? std::fabs(v) : 0.0;
                }
            }
            double pos_run = 0.0;
            double neg_run = 0.0;
            for (const std::size_t s : group) {
                const double value = value_of(spec, s, c);
                if (!axis.plottable(value)) {
                    continue;
                }
                double from = 0.0;
                double to = value;
                if (o.bar.stacked) {
                    const double v = p.full_bars ? (total > 0.0 ? value / total : 0.0) : value;
                    double& run = v >= 0.0 ? pos_run : neg_run;
                    from = run;
                    to = run + v;
                    run = to;
                }
                const float a = pixel(scene, axis, from);
                const float b = pixel(scene, axis, to);
                ChartBarRect r;
                r.rect = p.horizontal ? Rect{std::min(a, b), start, std::fabs(a - b), bar_w}
                                      : Rect{start, std::min(a, b), bar_w, std::fabs(a - b)};
                r.series = s;
                r.category = c;
                r.value = value;
                r.from = from;
                r.to = to;
                const float mid = start + bar_w * 0.5f;
                r.anchor = p.horizontal ? path::PointF{b, mid} : path::PointF{mid, b};
                scene.bars.push_back(r);
            }
        }
    }
}

void build_points(OptionsChartScene& scene, const ChartSpec& spec, const Plan& p) {
    const Rect& plot = scene.plot;
    scene.line_points.assign(p.series, {});
    const float hover_r = std::max(spec.options.markers.size, 3.0f);
    for (std::size_t s = 0; s < p.series; ++s) {
        if (p.kind[s] == ChartSeriesKind::Bar) {
            continue;
        }
        const ChartAxis& axis = scene.axes[p.axis[s]];
        const bool stacked_area = p.kind[s] == ChartSeriesKind::Area && spec.options.area_stacked;
        std::vector<path::PointF>& points = scene.line_points[s];
        points.reserve(p.categories);
        for (std::size_t c = 0; c < p.categories; ++c) {
            const double v = stacked_area ? p.area_top[s][c] : value_of(spec, s, c);
            const float x = plot.x + scene.category_frac[c] * plot.width;
            const float y =
                axis.plottable(v) ? pixel(scene, axis, v) : std::numeric_limits<float>::quiet_NaN();
            points.push_back({x, y});
            if (std::isfinite(y)) {
                scene.marks.push_back({{x, y}, hover_r, c});
                scene.mark_series.push_back(s);
            }
        }
    }
}

} // namespace

void build_composed_chart(OptionsChartScene& scene, const ChartSpec& spec,
                          const OptionsChartPalette& pal) {
    const Plan p = make_plan(spec);
    scene.composed = true;
    scene.horizontal = p.horizontal;
    scene.categories = p.categories;
    scene.series_kind = p.kind;
    scene.series_axis = p.axis;
    scene.series_below = p.below;
    for (std::size_t a = 0; a < p.axes; ++a) {
        scene.axes.push_back(make_axis_for(spec, p, a));
    }
    for (std::size_t c = 0; c < p.categories; ++c) {
        double f = (static_cast<double>(c) + 0.5) /
                   static_cast<double>(std::max<std::size_t>(p.categories, 1));
        if (p.place_on && p.categories > 1) {
            f = static_cast<double>(c) / static_cast<double>(p.categories - 1);
        }
        scene.category_frac.push_back(
            static_cast<float>(spec.options.xaxis.reversed ? 1.0 - f : f));
    }
    const ChartAxis& primary = scene.axes.front();
    scene.value_min = primary.min;
    scene.value_max = primary.max;
    scene.value_ticks = primary.ticks;
    scene.baseline = pixel(scene, primary, 0.0);
    build_bars(scene, spec, p);
    build_points(scene, spec, p);
    scene.shapes = composed_grid_shapes(spec, pal, scene, scene.axes);
    scene.static_shapes = scene.shapes.size();
    for (path::PathShape& shape :
         composed_content_shapes(spec, pal, scene, composed_static_geometry(spec, scene))) {
        scene.shapes.push_back(std::move(shape));
    }
}

float composed_value_pixel(const OptionsChartScene& scene, const ChartAxis& axis,
                           double value) noexcept {
    return pixel(scene, axis, value);
}

bool axis_on_right(const ChartSpec& spec, std::size_t axis) noexcept {
    const auto left = left_axis(spec);
    return !left.has_value() || *left != axis;
}

std::optional<std::size_t> left_axis(const ChartSpec& spec) noexcept {
    const std::size_t n = chart_axis_count(spec);
    for (std::size_t a = 0; a < n; ++a) {
        if (!chart_y_axis_options(spec, a).opposite) {
            return a;
        }
    }
    return std::nullopt;
}

} // namespace tessera::ui::chart::detail
