// SPDX-License-Identifier: MIT
//
// ChartInteraction: wheel zoom, drag pan, brush selection and the gesture-arena inputs.

#include "tessera/ui/chart/chart_interaction.hpp"
#include "tessera/ui/gesture.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {

void ChartInteraction::fire_zoomed() {
    if (!events_.on_zoomed) {
        return;
    }
    ChartZoomEvent e;
    e.x_min = viewport_.target_x().lo;
    e.x_max = viewport_.target_x().hi;
    e.y_min = viewport_.target_y().lo;
    e.y_max = viewport_.target_y().hi;
    e.reset = !viewport_.zoomed();
    events_.on_zoomed(e);
}

bool ChartInteraction::wheel(rendering::path::PointF pointer, double notches) {
    const auto f = fractions(pointer);
    if (!zoom_enabled() || !f || !viewport_.wheel(notches, f->first, f->second)) {
        return false;
    }
    if (!viewport_.animating()) {
        apply_window();
    }
    fire_zoomed();
    return true;
}

bool ChartInteraction::reset_zoom() {
    if (!zoom_enabled() || !viewport_.reset()) {
        return false;
    }
    if (!viewport_.animating()) {
        apply_window();
    }
    fire_zoomed();
    return true;
}

bool ChartInteraction::zoom_to_selection() {
    if (!zoom_enabled() || !brush_.selected() ||
        !viewport_.set_window(brush_.window(), viewport_.target_y())) {
        return false;
    }
    if (!viewport_.animating()) {
        apply_window();
    }
    fire_zoomed();
    return true;
}

std::optional<std::pair<float, float>> ChartInteraction::selection_pixels() const {
    if (scene_ == nullptr || !brush_.selected() || !(scene_->plot.width > 0.0f)) {
        return std::nullopt;
    }
    const ChartWindow& shown = viewport_.window_x();
    const auto& r = scene_->plot;
    const float origin = scene_->horizontal ? r.y : r.x;
    const float extent = scene_->horizontal ? r.height : r.width;
    const auto px = [&](double v) {
        const double t = std::clamp((v - shown.lo) / shown.span(), 0.0, 1.0);
        return origin + static_cast<float>(t) * extent;
    };
    return std::pair{px(brush_.window().lo), px(brush_.window().hi)};
}

bool ChartInteraction::drag_begin(rendering::path::PointF pointer) {
    const auto f = fractions(pointer);
    if (!f) {
        return false;
    }
    if (drag_mode_ == ChartDragMode::Select) {
        if (!base_.options.selection.enabled) {
            return false;
        }
        const ChartWindow& shown = viewport_.window_x();
        const double v = shown.lo + f->first * shown.span();
        ChartBrushHandle h = brush_.hit(v, brush_.domain().span() * 0.015);
        if (h == ChartBrushHandle::None) {
            h = ChartBrushHandle::Outside;
        }
        drag_selecting_ = brush_.begin_drag(h, v);
        return drag_selecting_;
    }
    if (!zoom_enabled() || !viewport_.zoomed()) {
        return false;
    }
    dragging_ = true;
    last_drag_ = pointer;
    return true;
}

bool ChartInteraction::drag_move(rendering::path::PointF pointer) {
    const auto f = fractions(pointer);
    if (!f) {
        return false;
    }
    if (drag_selecting_) {
        const ChartWindow& shown = viewport_.window_x();
        return brush_.drag_to(shown.lo + f->first * shown.span());
    }
    if (!dragging_) {
        return false;
    }
    const auto& r = scene_->plot;
    const double dx = (pointer.x - last_drag_.x) / r.width;
    const double dy = (pointer.y - last_drag_.y) / r.height;
    last_drag_ = pointer;
    // Category axis fraction first, then value axis (up is positive).
    const bool changed = scene_->horizontal ? viewport_.pan(dy, dx) : viewport_.pan(dx, -dy);
    if (changed) {
        apply_window();
    }
    return changed;
}

bool ChartInteraction::drag_end(rendering::path::PointF pointer) {
    (void)pointer;
    if (drag_selecting_) {
        drag_selecting_ = false;
        const bool ended = brush_.end_drag();
        if (ended && events_.on_selection) {
            events_.on_selection({brush_.window().lo, brush_.window().hi});
        }
        return ended;
    }
    if (!dragging_) {
        return false;
    }
    dragging_ = false;
    fire_zoomed();
    return true;
}

bool ChartInteraction::gesture(const GestureEvent& event) {
    if (!zoom_enabled() || scene_ == nullptr || !(scene_->plot.width > 0.0f) ||
        !(scene_->plot.height > 0.0f)) {
        return false;
    }
    const auto& r = scene_->plot;
    if (event.kind == GestureKind::Drag) {
        if (event.phase == GesturePhase::Began) {
            if (!viewport_.zoomed()) {
                return false;
            }
            dragging_ = true;
            gesture_dx_ = 0.0f;
            gesture_dy_ = 0.0f;
        }
        if (!dragging_) {
            return false;
        }
        if (event.phase == GesturePhase::Ended || event.phase == GesturePhase::Canceled) {
            dragging_ = false;
            if (event.phase == GesturePhase::Ended) {
                fire_zoomed();
            }
            return true;
        }
        const double dx = (event.dx - gesture_dx_) / r.width;
        const double dy = (event.dy - gesture_dy_) / r.height;
        gesture_dx_ = event.dx;
        gesture_dy_ = event.dy;
        const bool changed = scene_->horizontal ? viewport_.pan(dy, dx) : viewport_.pan(dx, -dy);
        if (changed) {
            apply_window();
        }
        return changed;
    }
    if (event.kind != GestureKind::Pinch) {
        return false;
    }
    if (event.phase == GesturePhase::Began) {
        viewport_.begin_pinch();
        return true;
    }
    if (event.phase == GesturePhase::Ended) {
        fire_zoomed();
        return true;
    }
    if (event.phase == GesturePhase::Canceled) {
        return false;
    }
    const auto f = fractions({event.x, event.y});
    if (!f || !viewport_.pinch(event.scale, f->first, f->second)) {
        return false;
    }
    apply_window();
    return true;
}

} // namespace tessera::ui::chart
