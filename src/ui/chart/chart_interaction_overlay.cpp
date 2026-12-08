// SPDX-License-Identifier: MIT
//
// ChartInteraction: the overlay model (crosshair, hover markers, tooltip, brush, reset button) and
// the pointer hit-testing of the legend and the reset button over the drawn scene.

#include "tessera/ui/chart/chart_interaction.hpp"
#include "tessera/ui/chart/chart_overlay.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {

bool ChartInteraction::over_reset(rendering::path::PointF pointer) const {
    if (scene_ == nullptr || drawn_spec_ == nullptr || !zoom_enabled() || !viewport_.zoomed()) {
        return false;
    }
    const rendering::rhi::Rect box = chart_reset_button_rect(*drawn_spec_, *scene_, text_);
    return box.width > 0.0f && box.contains(pointer.x, pointer.y);
}

bool ChartInteraction::over_ui(rendering::path::PointF pointer) const {
    return scene_ != nullptr &&
           (chart_legend_hit(*scene_, pointer).has_value() || over_reset(pointer));
}

bool ChartInteraction::update_ui_hover(rendering::path::PointF pointer) {
    bool changed = false;
    const bool hot = over_reset(pointer);
    if (hot != reset_hot_) {
        reset_hot_ = hot;
        changed = true;
    }
    const auto entry = scene_ != nullptr ? chart_legend_hit(*scene_, pointer) : std::nullopt;
    if (entry) {
        changed = legend_hover(*entry) || changed;
    } else {
        changed = legend_leave() || changed;
    }
    return changed;
}

ChartOverlayModel ChartInteraction::overlay_model() const {
    ChartOverlayModel m;
    m.zoomed = zoom_enabled() && viewport_.zoomed();
    m.reset_hot = reset_hot_ && m.zoomed;
    if (base_.options.selection.enabled) {
        m.selection = selection_pixels();
    }
    if (!tooltip_.visible || scene_ == nullptr) {
        return m;
    }
    m.tooltip = tooltip_;
    const float scale = text_.scale > 0.0f ? text_.scale : 1.0f;
    for (const ChartTooltipEntry& e : tooltip_.entries) {
        const auto drawn = to_drawn({e.series, e.index});
        if (!drawn) {
            continue;
        }
        ChartOverlayMarker marker;
        marker.color = e.color;
        const bool line_series =
            scene_->composed ? (drawn->series < scene_->series_kind.size() &&
                                scene_->series_kind[drawn->series] != ChartSeriesKind::Bar)
                             : (base_.type == ChartType::Line || base_.type == ChartType::Area);
        if (line_series) {
            if (drawn->series >= scene_->line_points.size() ||
                drawn->index >= scene_->line_points[drawn->series].size()) {
                continue;
            }
            const rendering::path::PointF p = scene_->line_points[drawn->series][drawn->index];
            if (!std::isfinite(p.y)) {
                continue;
            }
            marker.center = p;
            marker.radius = 4.0f * scale;
        } else if (base_.type == ChartType::Scatter || base_.type == ChartType::Bubble) {
            std::size_t at = scene_->marks.size();
            for (std::size_t i = 0; i < scene_->marks.size(); ++i) {
                if (scene_->mark_series[i] == drawn->series &&
                    scene_->marks[i].index == drawn->index) {
                    at = i;
                    break;
                }
            }
            if (at == scene_->marks.size()) {
                continue;
            }
            marker.center = scene_->marks[at].center;
            marker.radius = std::max(3.0f * scale, scene_->marks[at].radius);
        } else {
            continue; // bars have the band, not a dot
        }
        m.markers.push_back(marker);
    }
    return m;
}

} // namespace tessera::ui::chart
