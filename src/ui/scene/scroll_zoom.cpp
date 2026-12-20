// SPDX-License-Identifier: MIT

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scroll_zoom.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui {
namespace {

float sanitize_scale(float value, float fallback) {
    return std::isfinite(value) && value > 0.0f
               ? std::clamp(value, kScrollZoomMinScale, kScrollZoomMaxScale)
               : fallback;
}

// The pan range of one axis at `zoom`, in painted pixels (offset space).
float scaled_max(float content, float viewport, float zoom) {
    return std::max(0.0f, content * zoom - viewport);
}

} // namespace

float clamp_scroll_zoom(float zoom, float min_zoom, float max_zoom) {
    const float first = sanitize_scale(min_zoom, kScrollZoomDefaultMin);
    const float second = sanitize_scale(max_zoom, kScrollZoomDefaultMax);
    const float lo = std::min(first, second);
    const float hi = std::max(first, second);
    return std::clamp(std::isfinite(zoom) ? zoom : lo, lo, hi);
}

ScrollZoomState scroll_zoom_about(const Node& node, float target_zoom, float focus_x,
                                  float focus_y) {
    ScrollZoomState state;
    state.zoom = node.zoom();
    state.scroll_x = node.scroll_x();
    state.scroll_y = node.scroll_y();
    if (!node.zoomable()) {
        return state;
    }
    const float current = state.zoom > 0.0f ? state.zoom : 1.0f;
    const float next = clamp_scroll_zoom(target_zoom, node.min_zoom(), node.max_zoom());
    // Content point under the focus at the current scale; scaled content paints at
    // `content * zoom - offset`, so the inverse is `(focus + offset) / zoom`.
    const float content_x = (focus_x + state.scroll_x) / current;
    const float content_y = (focus_y + state.scroll_y) / current;
    const float max_x = scaled_max(node.content_width(), scrollport_width(node), next);
    const float max_y = scaled_max(node.content_height(), scrollport_height(node), next);
    state.zoom = next;
    state.scroll_x = std::clamp(content_x * next - focus_x, 0.0f, max_x);
    state.scroll_y = std::clamp(content_y * next - focus_y, 0.0f, max_y);
    return state;
}

bool apply_scroll_zoom(Node& node, float target_zoom, float focus_x, float focus_y) {
    if (!node.zoomable()) {
        return false;
    }
    const ScrollZoomState next = scroll_zoom_about(node, target_zoom, focus_x, focus_y);
    const bool zoom_changed = node.set_zoom(next.zoom);
    const bool offset_changed = node.set_scroll_offset(next.scroll_x, next.scroll_y);
    return zoom_changed || offset_changed;
}

} // namespace tessera::ui
