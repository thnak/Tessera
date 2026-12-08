// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_keynav.hpp"
#include "tessera/ui/chart/chart_tooltip.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace tessera::ui::chart {

namespace {

bool scatter_type(const ChartSpec& spec) noexcept {
    return spec.type == ChartType::Scatter || spec.type == ChartType::Bubble;
}

bool present(const ChartSpec& spec, std::size_t series, std::size_t index) noexcept {
    if (series >= spec.series.size() || index >= chart_point_count(spec, series)) {
        return false;
    }
    if (scatter_type(spec)) {
        const ChartScatterPoint& p = spec.series[series].points[index];
        return std::isfinite(p.x) && std::isfinite(p.y);
    }
    return std::isfinite(spec.series[series].data[index]);
}

// The nearest present point from `from` stepping by `dir` (-1 or +1); nullopt at the end.
std::optional<std::size_t> step_index(const ChartSpec& spec, std::size_t series, std::size_t from,
                                      int dir) noexcept {
    const std::size_t n = chart_point_count(spec, series);
    std::int64_t i = static_cast<std::int64_t>(from) + dir;
    while (i >= 0 && i < static_cast<std::int64_t>(n)) {
        if (present(spec, series, static_cast<std::size_t>(i))) {
            return static_cast<std::size_t>(i);
        }
        i += dir;
    }
    return std::nullopt;
}

std::optional<std::size_t> edge_index(const ChartSpec& spec, std::size_t series,
                                      bool last) noexcept {
    const std::size_t n = chart_point_count(spec, series);
    if (last) {
        return n == 0 ? std::nullopt : step_index(spec, series, n, -1);
    }
    return present(spec, series, 0) ? std::optional<std::size_t>{0}
                                    : step_index(spec, series, 0, 1);
}

// The series next to `series` in `dir` that has a present point at or near `index`.
std::optional<ChartFocus> other_series(const ChartSpec& spec, const ChartFocus& f,
                                       int dir) noexcept {
    std::int64_t s = static_cast<std::int64_t>(f.series) + dir;
    for (; s >= 0 && s < static_cast<std::int64_t>(spec.series.size()); s += dir) {
        const auto us = static_cast<std::size_t>(s);
        const std::size_t n = chart_point_count(spec, us);
        if (n == 0) {
            continue;
        }
        const std::size_t at = std::min(f.index, n - 1);
        if (present(spec, us, at)) {
            return ChartFocus{us, at};
        }
        if (const auto back = step_index(spec, us, at, -1)) {
            return ChartFocus{us, *back};
        }
        if (const auto fwd = step_index(spec, us, at, 1)) {
            return ChartFocus{us, *fwd};
        }
    }
    return std::nullopt;
}

} // namespace

std::size_t chart_point_count(const ChartSpec& spec, std::size_t series) noexcept {
    if (series >= spec.series.size()) {
        return 0;
    }
    return scatter_type(spec) ? spec.series[series].points.size() : spec.series[series].data.size();
}

std::string chart_point_label(const ChartSpec& spec, std::size_t series, std::size_t index) {
    if (series >= spec.series.size() || index >= chart_point_count(spec, series)) {
        return {};
    }
    const std::string name = spec.series[series].name.empty() ? std::format("Series {}", series + 1)
                                                              : spec.series[series].name;
    if (scatter_type(spec)) {
        const ChartScatterPoint& p = spec.series[series].points[index];
        const std::string xy =
            std::isfinite(p.z)
                ? std::format("({}, {}, {})", format_chart_value(p.x), format_chart_value(p.y),
                              format_chart_value(p.z))
                : std::format("({}, {})", format_chart_value(p.x), format_chart_value(p.y));
        return std::format("{}, point {}: {}", name, index + 1, xy);
    }
    const auto& names = spec.options.xaxis.categories;
    const std::string category = index < names.size() ? names[index] : std::to_string(index + 1);
    return std::format("{}, {}: {}", name, category,
                       format_chart_value(spec.series[series].data[index]));
}

ChartKeyNavResult ChartKeyNav::key(const ChartSpec& spec, ChartKey key) {
    ChartKeyNavResult result;
    if (spec.series.empty()) {
        return result;
    }
    if (key == ChartKey::Escape) {
        result.handled = focus_.has_value();
        focus_.reset();
        result.moved = result.handled;
        return result;
    }
    result.handled = true;
    if (key == ChartKey::Enter || key == ChartKey::Space) {
        result.activated = focus_.has_value();
        return result;
    }
    if (!focus_) {
        for (std::size_t s = 0; s < spec.series.size(); ++s) {
            if (const auto first = edge_index(spec, s, false)) {
                focus_ = ChartFocus{s, *first};
                result.moved = true;
                return result;
            }
        }
        return result;
    }
    std::optional<ChartFocus> next;
    switch (key) {
    case ChartKey::Left:
    case ChartKey::Right:
        if (const auto i =
                step_index(spec, focus_->series, focus_->index, key == ChartKey::Left ? -1 : 1)) {
            next = ChartFocus{focus_->series, *i};
        }
        break;
    case ChartKey::Up:
    case ChartKey::Down:
        next = other_series(spec, *focus_, key == ChartKey::Up ? -1 : 1);
        break;
    case ChartKey::Home:
    case ChartKey::End:
        if (const auto i = edge_index(spec, focus_->series, key == ChartKey::End)) {
            next = ChartFocus{focus_->series, *i};
        }
        break;
    case ChartKey::Enter:
    case ChartKey::Space:
    case ChartKey::Escape:
        break;
    }
    if (next && !(*next == *focus_)) {
        focus_ = next;
        result.moved = true;
    }
    return result;
}

bool ChartKeyNav::set_focus(const ChartSpec& spec, std::size_t series, std::size_t index) {
    if (!present(spec, series, index)) {
        return false;
    }
    const ChartFocus f{series, index};
    const bool changed = !(focus_ && *focus_ == f);
    focus_ = f;
    return changed;
}

void ChartKeyNav::validate(const ChartSpec& spec) {
    if (focus_ && !present(spec, focus_->series, focus_->index)) {
        focus_.reset();
    }
}

rendering::rhi::Rect chart_point_bounds(const ChartSpec& spec, const OptionsChartScene& scene,
                                        std::size_t series, std::size_t index) {
    constexpr float kLineHalf = 5.0f;
    switch (spec.type) {
    case ChartType::Bar:
        for (const ChartBarRect& bar : scene.bars) {
            if (bar.series == series && bar.category == index) {
                return bar.rect;
            }
        }
        break;
    case ChartType::Line:
    case ChartType::Area:
        if (series < scene.line_points.size() && index < scene.line_points[series].size()) {
            const rendering::path::PointF p = scene.line_points[series][index];
            if (std::isfinite(p.y)) {
                return {p.x - kLineHalf, p.y - kLineHalf, kLineHalf * 2.0f, kLineHalf * 2.0f};
            }
        }
        break;
    case ChartType::Scatter:
    case ChartType::Bubble:
        for (std::size_t i = 0; i < scene.marks.size(); ++i) {
            if (scene.mark_series[i] == series && scene.marks[i].index == index) {
                const auto& m = scene.marks[i];
                return {m.center.x - m.radius, m.center.y - m.radius, m.radius * 2.0f,
                        m.radius * 2.0f};
            }
        }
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
    return {};
}

std::vector<ChartKeyNavChild> chart_keynav_children(const ChartSpec& spec,
                                                    const OptionsChartScene& scene,
                                                    const std::optional<ChartFocus>& focus,
                                                    std::size_t max) {
    std::vector<ChartKeyNavChild> out;
    if (spec.series.empty() || max == 0) {
        return out;
    }
    const std::size_t series = focus ? std::min(focus->series, spec.series.size() - 1) : 0;
    const std::size_t n = chart_point_count(spec, series);
    const std::size_t centre = focus ? focus->index : 0;
    const std::size_t first = centre > max / 2 ? centre - max / 2 : 0;
    for (std::size_t i = first; i < n && out.size() < max; ++i) {
        ChartKeyNavChild child;
        child.point = {series, i};
        child.label = chart_point_label(spec, series, i);
        child.bounds = chart_point_bounds(spec, scene, series, i);
        child.focused = focus && *focus == child.point;
        out.push_back(std::move(child));
    }
    return out;
}

} // namespace tessera::ui::chart
