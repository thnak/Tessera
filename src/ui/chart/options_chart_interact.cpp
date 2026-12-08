// SPDX-License-Identifier: MIT
//
// Hit keys, selection, series highlight and the dynamic update API of OptionsChartRaster. The
// drawing of these states is options_chart_animation.cpp and options_chart_line_anim.cpp.

#include "tessera/ui/chart/chart_layout_probe.hpp"
#include "tessera/ui/chart/options_chart.hpp"
#include "tessera/ui/chart/options_chart_animation.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace tessera::ui::chart {
namespace {

// How far from a line or area point a pointer still counts as on it, in logical pixels.
constexpr float kLinePointReach = 10.0f;

} // namespace

std::optional<std::size_t> OptionsChartRaster::key_at(path::PointF point) const {
    if (!scene_ready_ || spec_changed_ || state_ != ChartEmptyState::None) {
        return std::nullopt;
    }
    const ChartSpec& spec = config_.spec;
    if (scene_.composed) { // a line or area point near the pointer (drawn on top), else the column
        if (const auto mark = probe_scatter(scene_.marks, point)) {
            return options_chart_key(options_chart_series_id(spec, scene_.mark_series[mark->index]),
                                     scene_.marks[mark->index].index);
        }
        if (const auto hit = probe_bar(scene_.bars, point)) {
            return options_chart_key(options_chart_series_id(spec, hit->series), hit->category);
        }
        return std::nullopt;
    }
    if (spec.type == ChartType::Bar) {
        if (const auto hit = probe_bar(scene_.bars, point)) {
            return options_chart_key(options_chart_series_id(spec, hit->series), hit->category);
        }
        return std::nullopt;
    }
    if (spec.type == ChartType::Line || spec.type == ChartType::Area) {
        const float scale = config_.text.scale > 0.0f ? config_.text.scale : 1.0f;
        float best = kLinePointReach * scale;
        best *= best;
        std::optional<std::size_t> key;
        for (std::size_t s = 0; s < scene_.line_points.size(); ++s) {
            for (std::size_t i = 0; i < scene_.line_points[s].size(); ++i) {
                const path::PointF p = scene_.line_points[s][i];
                if (!std::isfinite(p.y)) {
                    continue;
                }
                const float d2 =
                    (p.x - point.x) * (p.x - point.x) + (p.y - point.y) * (p.y - point.y);
                if (d2 <= best) {
                    best = d2;
                    key = options_chart_key(options_chart_series_id(spec, s), i);
                }
            }
        }
        return key;
    }
    if (const auto hit = probe_scatter(scene_.marks, point)) {
        return options_chart_key(options_chart_series_id(spec, scene_.mark_series[hit->index]),
                                 scene_.marks[hit->index].index);
    }
    return std::nullopt;
}

bool OptionsChartRaster::toggle_select_point(path::PointF point) {
    const std::optional<std::size_t> key = key_at(point);
    if (!key.has_value()) {
        return false;
    }
    selection_.toggle(*key, config_.spec.options.states.allow_multiple_selection);
    invalid_ = true;
    return true;
}

bool OptionsChartRaster::set_selected_keys(std::vector<std::size_t> keys) {
    if (!selection_.set(std::move(keys))) {
        return false;
    }
    invalid_ = true;
    return true;
}

bool OptionsChartRaster::clear_selection() {
    if (!selection_.clear()) {
        return false;
    }
    invalid_ = true;
    return true;
}

bool OptionsChartRaster::loading_animates() const noexcept {
    const ChartAnimationOptions& a = config_.spec.options.animations;
    return state_ == ChartEmptyState::Loading && a.enabled && !a.reduced_motion &&
           !host_reduced_motion_;
}

namespace {

bool snaps(const ChartAnimationOptions& a, bool host_reduced) noexcept {
    return !a.enabled || a.reduced_motion || host_reduced || !(a.hover_ms > 0.0);
}

} // namespace

bool OptionsChartRaster::advance_highlight(double dt_ms) {
    if (highlight_value_ == highlight_target_) {
        return false;
    }
    const ChartAnimationOptions& a = config_.spec.options.animations;
    if (snaps(a, host_reduced_motion_)) {
        highlight_value_ = highlight_target_;
    } else if (dt_ms > 0.0 && std::isfinite(dt_ms)) {
        const float step = static_cast<float>(dt_ms / a.hover_ms);
        highlight_value_ = highlight_value_ < highlight_target_
                               ? std::min(highlight_target_, highlight_value_ + step)
                               : std::max(highlight_target_, highlight_value_ - step);
    } else {
        return false;
    }
    if (highlight_value_ == 0.0f && highlight_target_ == 0.0f) {
        highlight_id_.reset();
    }
    return true;
}

bool OptionsChartRaster::set_series_highlight(std::optional<std::size_t> series) {
    const ChartAnimationOptions& a = config_.spec.options.animations;
    const bool instant = snaps(a, host_reduced_motion_);
    if (!series.has_value()) {
        if (!highlight_id_.has_value() || highlight_target_ == 0.0f) {
            return false;
        }
        highlight_target_ = 0.0f;
    } else {
        if (*series >= config_.spec.series.size()) {
            return false;
        }
        const std::size_t id = options_chart_series_id(config_.spec, *series);
        if (highlight_id_ == id && highlight_target_ == 1.0f) {
            return false;
        }
        highlight_id_ = id;
        highlight_target_ = 1.0f;
    }
    if (instant) {
        highlight_value_ = highlight_target_;
        if (highlight_value_ == 0.0f) {
            highlight_id_.reset();
        }
    }
    invalid_ = true;
    return true;
}

std::optional<std::size_t> OptionsChartRaster::series_highlight() const noexcept {
    if (!highlight_id_.has_value() || highlight_target_ == 0.0f) {
        return std::nullopt;
    }
    return options_chart_series_slot(config_.spec, *highlight_id_);
}

bool OptionsChartRaster::update_series(std::vector<ChartSeriesSpec> series, bool animate,
                                       std::vector<ChartDiagnostic>* diagnostics) {
    return replace_spec(chart_with_series(authored_, std::move(series)), animate, diagnostics);
}

bool OptionsChartRaster::update_options(const ChartOptions& options, bool animate,
                                        std::vector<ChartDiagnostic>* diagnostics) {
    return replace_spec(chart_with_options(authored_, options), animate, diagnostics);
}

bool OptionsChartRaster::append_data(const ChartAppend& append, bool animate,
                                     std::vector<ChartDiagnostic>* diagnostics) {
    std::optional<ChartSpec> next = chart_with_appended(authored_, append);
    if (!next.has_value()) {
        if (diagnostics != nullptr) {
            diagnostics->assign(
                1, ChartDiagnostic{ChartDiagnosticSeverity::Error, "TESSERA_CHART_APPEND",
                                   "append.series",
                                   "the series does not exist or nothing is appended"});
        }
        return false;
    }
    return replace_spec(std::move(*next), animate, diagnostics);
}

} // namespace tessera::ui::chart
