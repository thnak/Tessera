// SPDX-License-Identifier: MIT

#include "options_chart_composed.hpp"
#include "tessera/ui/chart/chart_layout_probe.hpp"
#include "tessera/ui/chart/chart_tooltip.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>

namespace tessera::ui::chart {

namespace {

using rendering::path::PointF;

bool inside(const rendering::rhi::Rect& r, PointF p) noexcept {
    return p.x >= r.x && p.x <= r.right() && p.y >= r.y && p.y <= r.bottom();
}

std::string category_title(const ChartSpec& spec, std::size_t category) {
    const auto& names = spec.options.xaxis.categories;
    return category < names.size() ? names[category] : std::to_string(category + 1);
}

std::string series_name(const ChartSpec& spec, std::size_t series) {
    return spec.series[series].name.empty() ? std::format("Series {}", series + 1)
                                            : spec.series[series].name;
}

double datum(const ChartSpec& spec, std::size_t series, std::size_t index) noexcept {
    const auto& data = spec.series[series].data;
    return index < data.size() ? data[index] : std::numeric_limits<double>::quiet_NaN();
}

ChartTooltipEntry entry_for(const ChartSpec& spec, const OptionsChartPalette& pal,
                            std::size_t series, std::size_t index, double value) {
    ChartTooltipEntry e;
    e.series = series;
    e.index = index;
    e.series_name = series_name(spec, series);
    e.value_text = format_chart_value(value);
    e.value = value;
    e.color = pal.series.empty() ? rendering::path::Rgba8{0, 0, 0, 255}
                                 : pal.series[series % pal.series.size()];
    return e;
}

// The centre, along the category axis, of each category that has a drawn bar.
struct CategoryCentre {
    std::size_t category = 0;
    float lo = 0.0f;
    float hi = 0.0f;
    [[nodiscard]] float centre() const noexcept {
        return (lo + hi) * 0.5f;
    }
};

std::vector<CategoryCentre> bar_centres(const OptionsChartScene& scene) {
    std::vector<CategoryCentre> out;
    for (const ChartBarRect& bar : scene.bars) {
        const float c = scene.horizontal ? bar.rect.y + bar.rect.height * 0.5f
                                         : bar.rect.x + bar.rect.width * 0.5f;
        auto it = std::ranges::find(out, bar.category, &CategoryCentre::category);
        if (it == out.end()) {
            out.push_back({bar.category, c, c});
        } else {
            it->lo = std::min(it->lo, c); // a group's centre is between its outer bars
            it->hi = std::max(it->hi, c);
        }
    }
    return out;
}

void fill_bars(const ChartSpec& spec, const OptionsChartScene& scene,
               const OptionsChartPalette& pal, PointF pointer, bool shared, ChartTooltip& tip) {
    std::size_t category = 0;
    PointF anchor;
    if (shared) {
        const auto centres = bar_centres(scene);
        float best = std::numeric_limits<float>::infinity();
        bool found = false;
        for (const CategoryCentre& c : centres) {
            const float d = std::fabs(c.centre() - (scene.horizontal ? pointer.y : pointer.x));
            if (d < best) {
                best = d;
                category = c.category;
                found = true;
            }
        }
        if (!found) {
            return;
        }
        const float centre =
            std::ranges::find(centres, category, &CategoryCentre::category)->centre();
        anchor = scene.horizontal ? PointF{pointer.x, centre} : PointF{centre, pointer.y};
    } else {
        const auto hit = probe_bar(scene.bars, pointer);
        if (!hit) {
            return;
        }
        category = hit->category;
        anchor = hit->anchor;
        tip.entries.push_back(
            entry_for(spec, pal, hit->series, category, scene.bars[hit->index].value));
        tip.title = category_title(spec, category);
        tip.crosshair = scene.horizontal ? ChartCrosshair{false, true, 0.0f, anchor.y}
                                         : ChartCrosshair{true, false, anchor.x, 0.0f};
        tip.position = anchor;
        tip.visible = true;
        return;
    }
    for (const ChartBarRect& bar : scene.bars) {
        if (bar.category == category) {
            tip.entries.push_back(entry_for(spec, pal, bar.series, category, bar.value));
        }
    }
    std::ranges::stable_sort(tip.entries, {}, &ChartTooltipEntry::series);
    tip.title = category_title(spec, category);
    tip.crosshair = scene.horizontal ? ChartCrosshair{false, true, 0.0f, anchor.y}
                                     : ChartCrosshair{true, false, anchor.x, 0.0f};
    tip.position = anchor;
    tip.visible = !tip.entries.empty();
}

void fill_lines(const ChartSpec& spec, const OptionsChartScene& scene,
                const OptionsChartPalette& pal, PointF pointer, bool shared, ChartTooltip& tip) {
    // The category whose x is nearest the pointer; every series draws one point per category.
    std::size_t category = 0;
    float best = std::numeric_limits<float>::infinity();
    bool found = false;
    for (const auto& points : scene.line_points) {
        for (std::size_t c = 0; c < points.size(); ++c) {
            const float d = std::fabs(points[c].x - pointer.x);
            if (std::isfinite(points[c].y) && d < best) {
                best = d;
                category = c;
                found = true;
            }
        }
    }
    if (!found) {
        return;
    }
    float x = pointer.x;
    std::size_t nearest = 0;
    float nearest_dy = std::numeric_limits<float>::infinity();
    float nearest_y = 0.0f;
    for (std::size_t s = 0; s < scene.line_points.size(); ++s) {
        const auto& points = scene.line_points[s];
        if (category >= points.size() || !std::isfinite(points[category].y)) {
            continue;
        }
        x = points[category].x;
        const float dy = std::fabs(points[category].y - pointer.y);
        if (dy < nearest_dy) {
            nearest_dy = dy;
            nearest = s;
            nearest_y = points[category].y;
        }
        if (shared) {
            tip.entries.push_back(entry_for(spec, pal, s, category, datum(spec, s, category)));
        }
    }
    if (!shared) {
        tip.entries.push_back(
            entry_for(spec, pal, nearest, category, datum(spec, nearest, category)));
    }
    tip.title = category_title(spec, category);
    tip.crosshair =
        shared ? ChartCrosshair{true, false, x, 0.0f} : ChartCrosshair{true, true, x, nearest_y};
    tip.position = shared ? PointF{x, pointer.y} : PointF{x, nearest_y};
    tip.visible = !tip.entries.empty();
}

// A composed chart (columns, lines and areas): shared lists every drawn series at the category
// nearest the pointer, otherwise the column under it or the nearest line or area point.
void fill_composed(const ChartSpec& spec, const OptionsChartScene& scene,
                   const OptionsChartPalette& pal, PointF pointer, bool shared, ChartTooltip& tip) {
    const auto colour = [&](std::size_t s, std::size_t c) {
        return detail::composed_point_color(spec, pal, s, c);
    };
    const auto centre = [&](std::size_t c) {
        return scene.horizontal ? scene.plot.y + scene.category_frac[c] * scene.plot.height
                                : scene.plot.x + scene.category_frac[c] * scene.plot.width;
    };
    if (!shared) {
        std::size_t series = 0;
        std::size_t category = 0;
        PointF anchor;
        double value = 0.0;
        if (const auto mark = probe_scatter(scene.marks, pointer)) { // lines draw over the columns
            series = scene.mark_series[mark->index];
            category = scene.marks[mark->index].index;
            anchor = mark->anchor;
            value = datum(spec, series, category);
        } else if (const auto hit = probe_bar(scene.bars, pointer)) {
            series = hit->series;
            category = hit->category;
            anchor = hit->anchor;
            value = scene.bars[hit->index].value;
        } else {
            return;
        }
        ChartTooltipEntry e = entry_for(spec, pal, series, category, value);
        e.color = colour(series, category);
        tip.entries.push_back(std::move(e));
        tip.title = category_title(spec, category);
        tip.crosshair = scene.horizontal ? ChartCrosshair{false, true, 0.0f, anchor.y}
                                         : ChartCrosshair{true, false, anchor.x, 0.0f};
        tip.position = anchor;
        tip.visible = true;
        return;
    }
    std::size_t category = 0;
    float best = std::numeric_limits<float>::infinity();
    for (std::size_t c = 0; c < scene.category_frac.size(); ++c) {
        const float d = std::fabs(centre(c) - (scene.horizontal ? pointer.y : pointer.x));
        if (d < best) {
            best = d;
            category = c;
        }
    }
    if (!(best < std::numeric_limits<float>::infinity())) {
        return;
    }
    for (std::size_t s = 0; s < spec.series.size(); ++s) {
        const bool drawn =
            scene.series_kind[s] == ChartSeriesKind::Bar
                ? std::ranges::any_of(scene.bars,
                                      [&](const ChartBarRect& b) {
                                          return b.series == s && b.category == category;
                                      })
                : (category < scene.line_points[s].size() &&
                   std::isfinite(scene.line_points[s][category].y));
        if (drawn) {
            ChartTooltipEntry e = entry_for(spec, pal, s, category, datum(spec, s, category));
            e.color = colour(s, category);
            tip.entries.push_back(std::move(e));
        }
    }
    tip.title = category_title(spec, category);
    const float c = centre(category);
    tip.crosshair = scene.horizontal ? ChartCrosshair{false, true, 0.0f, c}
                                     : ChartCrosshair{true, false, c, 0.0f};
    tip.position = scene.horizontal ? PointF{pointer.x, c} : PointF{c, pointer.y};
    tip.visible = !tip.entries.empty();
}

void fill_scatter(const ChartSpec& spec, const OptionsChartScene& scene,
                  const OptionsChartPalette& pal, PointF pointer, ChartTooltip& tip) {
    const auto hit = probe_scatter(scene.marks, pointer);
    if (!hit) {
        return;
    }
    const std::size_t series = scene.mark_series[hit->index];
    const ChartScatterPoint& p = spec.series[series].points[hit->category];
    ChartTooltipEntry e = entry_for(spec, pal, series, hit->category, p.y);
    e.value_text = std::isfinite(p.z)
                       ? std::format("({}, {}, {})", format_chart_value(p.x),
                                     format_chart_value(p.y), format_chart_value(p.z))
                       : std::format("({}, {})", format_chart_value(p.x), format_chart_value(p.y));
    tip.title = format_chart_value(p.x);
    tip.entries.push_back(std::move(e));
    tip.crosshair = ChartCrosshair{true, true, hit->anchor.x, hit->anchor.y};
    tip.position = hit->anchor;
    tip.visible = true;
}

} // namespace

std::string format_chart_value(double value) {
    if (std::isnan(value)) {
        return "NaN";
    }
    if (std::isinf(value)) {
        return value > 0 ? "inf" : "-inf";
    }
    return std::format("{:.6g}", value);
}

namespace {

ChartTooltip build_impl(const ChartSpec& spec, const OptionsChartScene& scene, PointF pointer,
                        bool shared, bool honour_enabled) {
    ChartTooltip tip;
    const ChartTooltipOptions& opt = spec.options.tooltip;
    if ((honour_enabled && !opt.enabled) || scene.shapes.empty() || !inside(scene.plot, pointer) ||
        !(std::isfinite(pointer.x) && std::isfinite(pointer.y))) {
        return tip;
    }
    const OptionsChartPalette pal = options_chart_palette(spec.options);
    if (scene.composed) {
        fill_composed(spec, scene, pal, pointer, shared, tip);
    } else {
        switch (spec.type) {
        case ChartType::Bar:
            fill_bars(spec, scene, pal, pointer, shared, tip);
            break;
        case ChartType::Line:
        case ChartType::Area:
            fill_lines(spec, scene, pal, pointer, shared, tip);
            break;
        case ChartType::Scatter:
        case ChartType::Bubble:
            fill_scatter(spec, scene, pal, pointer, tip);
            break;
        case ChartType::Pie:
        case ChartType::Donut:
        case ChartType::RadialBar: // the polar group has its own raster, hit model and keyboard
        case ChartType::Gauge:     // (polar_chart.hpp)
        case ChartType::PolarArea:
        case ChartType::Radar:
        case ChartType::Funnel:
        case ChartType::Pyramid:
            break;
        }
    }
    if (!tip.visible) {
        return tip;
    }
    if (spec.options.xaxis.crosshair.enabled) { // a guide at the pointer on each enabled axis
        tip.crosshair.vertical = true;
    }
    if (spec.options.yaxis.crosshair.enabled && !scene.horizontal) {
        tip.crosshair.horizontal = true;
        tip.crosshair.y = pointer.y;
    }
    if (opt.fixed) {
        tip.position = PointF{scene.plot.x + opt.fixed_x, scene.plot.y + opt.fixed_y};
    } else if (opt.follow_cursor) {
        tip.position = pointer;
    }
    return tip;
}

} // namespace

ChartTooltip build_chart_tooltip(const ChartSpec& spec, const OptionsChartScene& scene,
                                 PointF pointer) {
    return build_impl(spec, scene, pointer, spec.options.tooltip.shared, true);
}

std::optional<ChartTooltipEntry> chart_datum_at(const ChartSpec& spec,
                                                const OptionsChartScene& scene, PointF pointer) {
    ChartTooltip tip = build_impl(spec, scene, pointer, false, false);
    if (!tip.visible || tip.entries.empty()) {
        return std::nullopt;
    }
    return std::move(tip.entries.front());
}

} // namespace tessera::ui::chart
