// SPDX-License-Identifier: MIT

// MapView input: pointer drag, wheel, pinch, keyboard and the accessibility text.

#include "tessera/ui/map/map_view.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace tessera::ui::map {

namespace {
constexpr double kDragThreshold = 4.0;

std::string coordinate(double v, char positive, char negative) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.4f %c", std::fabs(v), v < 0 ? negative : positive);
    return buf;
}
} // namespace

void MapView::pointer_down(ScreenPoint p) {
    zoom_anim_.active = false;
    pointer_down_ = true;
    drag_active_ = false;
    down_at_ = last_ = p;
}

void MapView::pointer_move(ScreenPoint p) {
    if (!pointer_down_) {
        return;
    }
    if (!drag_active_) {
        const double dx = p.x - down_at_.x;
        const double dy = p.y - down_at_.y;
        if (dx * dx + dy * dy < kDragThreshold * kDragThreshold) {
            return;
        }
        drag_active_ = true;
    }
    view_.pan_by(p.x - last_.x, p.y - last_.y);
    last_ = p;
    changed();
}

void MapView::pointer_up(ScreenPoint p) {
    const bool was_click = pointer_down_ && !drag_active_;
    pointer_down_ = false;
    drag_active_ = false;
    if (!was_click) {
        return;
    }
    if (const auto hit = markers_.hit_test(view_, p)) {
        if (const auto index = markers_.index_of(*hit)) {
            focus_marker(*index);
        }
        if (on_marker_activated_) {
            on_marker_activated_(*hit);
        }
    }
}

void MapView::pointer_cancel() {
    pointer_down_ = false;
    drag_active_ = false;
}

void MapView::wheel(ScreenPoint anchor, double notches) {
    if (!std::isfinite(notches)) {
        return;
    }
    const double base = zoom_anim_.active ? zoom_anim_.to : view_.zoom;
    zoom_to(base + notches * config_.wheel_zoom_per_notch, anchor);
}

void MapView::pinch_begin() {
    zoom_anim_.active = false;
    pinch_start_zoom_ = view_.zoom;
}

void MapView::pinch_update(double scale, ScreenPoint focal) {
    if (!(scale > 0.0) || !std::isfinite(scale)) {
        return;
    }
    // Follows the fingers directly: no tween, in or out of reduced motion.
    view_.zoom_about(pinch_start_zoom_ + std::log2(scale), focal);
    changed();
}

void MapView::pinch_end() {}

void MapView::focus_marker(std::size_t index) {
    const Marker& m = markers_.markers()[index];
    focused_ = m.id;
    const ScreenPoint s = view_.to_screen(m.position);
    if (s.x < 0 || s.y < 0 || s.x > view_.width || s.y > view_.height) {
        view_.center = m.position;
        view_.clamp();
    }
    char buf[32];
    std::snprintf(buf, sizeof buf, ", %zu of %zu", index + 1, markers_.markers().size());
    announce("Marker " + m.label + buf);
}

void MapView::announce(std::string text) {
    live_ = std::move(text);
    changed();
}

bool MapView::key(MapKey key) {
    const ScreenPoint mid{view_.width / 2.0, view_.height / 2.0};
    const double step = config_.key_pan_pixels;
    const std::size_t n = markers_.markers().size();
    switch (key) {
    case MapKey::PanLeft:
        view_.pan_by(step, 0);
        break;
    case MapKey::PanRight:
        view_.pan_by(-step, 0);
        break;
    case MapKey::PanUp:
        view_.pan_by(0, step);
        break;
    case MapKey::PanDown:
        view_.pan_by(0, -step);
        break;
    case MapKey::ZoomIn:
    case MapKey::ZoomOut: {
        const double base = zoom_anim_.active ? zoom_anim_.to : view_.zoom;
        const double target = std::round(base) + (key == MapKey::ZoomIn ? 1.0 : -1.0);
        zoom_to(target, mid);
        char buf[24];
        std::snprintf(buf, sizeof buf, "Zoom %.0f",
                      std::clamp(target, view_.min_zoom, view_.max_zoom));
        announce(buf);
        return true;
    }
    case MapKey::Reset:
        zoom_anim_.active = false;
        view_ = initial_;
        announce("View reset");
        return true;
    case MapKey::NextMarker:
    case MapKey::PreviousMarker: {
        if (n == 0) {
            return false;
        }
        const auto current = focused_ ? markers_.index_of(*focused_) : std::nullopt;
        const std::size_t next =
            !current ? (key == MapKey::NextMarker ? 0 : n - 1)
                     : (key == MapKey::NextMarker ? (*current + 1) % n : (*current + n - 1) % n);
        focus_marker(next);
        return true;
    }
    case MapKey::ActivateMarker:
        if (!focused_ || !on_marker_activated_) {
            return false;
        }
        on_marker_activated_(*focused_);
        return true;
    }
    changed();
    return true;
}

MapAccessibility MapView::accessibility() const {
    MapAccessibility a;
    a.label = config_.label;
    a.marker_count = markers_.markers().size();
    a.loading = loader_.in_flight() != 0 || loader_.pending() != 0;
    char zoom[32];
    std::snprintf(zoom, sizeof zoom, "Zoom %.1f. ", view_.zoom);
    a.value = zoom;
    a.value += "Center " + coordinate(view_.center.lat, 'N', 'S') + ", " +
               coordinate(view_.center.lng, 'E', 'W') + ". ";
    a.value += std::to_string(a.marker_count) + (a.marker_count == 1 ? " marker." : " markers.");
    if (a.loading) {
        a.value += " Loading tiles.";
    }
    a.live = live_;
    return a;
}

} // namespace tessera::ui::map
