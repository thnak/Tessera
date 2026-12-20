// SPDX-License-Identifier: MIT

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scroll_motion.hpp"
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

// Ease-out cubic: fast at the start, settling on the target. Deterministic and allocation-free.
float ease_out_cubic(float t) {
    const float inverse = 1.0f - t;
    return 1.0f - inverse * inverse * inverse;
}

// One animation step's scale and anchored offsets.
ScrollZoomState animation_state(const Node& node, const ScrollZoomAnimation& animation) {
    const float t = animation.duration > 0.0f
                        ? std::clamp(animation.elapsed / animation.duration, 0.0f, 1.0f)
                        : 1.0f;
    const float zoom = clamp_scroll_zoom(
        animation.from_zoom + (animation.to_zoom - animation.from_zoom) * ease_out_cubic(t),
        node.min_zoom(), node.max_zoom());
    ScrollZoomState state;
    state.zoom = zoom;
    const float max_x = scaled_max(node.content_width(), scrollport_width(node), zoom);
    const float max_y = scaled_max(node.content_height(), scrollport_height(node), zoom);
    state.scroll_x = std::clamp(animation.content_x * zoom - animation.focus_x, 0.0f, max_x);
    state.scroll_y = std::clamp(animation.content_y * zoom - animation.focus_y, 0.0f, max_y);
    return state;
}

void apply_zoom_state(Node& node, const ScrollZoomState& state) {
    (void)node.set_zoom(state.zoom);
    (void)node.set_scroll_offset(state.scroll_x, state.scroll_y);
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
    // A direct pinch request owns the scale now: drop an in-flight double-tap animation so the two
    // never fight over the same offset on alternating frames.
    if (node.scroll_zoom_animation().active()) {
        node.clear_scroll_zoom_animation();
    }
    const ScrollZoomState next = scroll_zoom_about(node, target_zoom, focus_x, focus_y);
    const bool zoom_changed = node.set_zoom(next.zoom);
    const bool offset_changed = node.set_scroll_offset(next.scroll_x, next.scroll_y);
    return zoom_changed || offset_changed;
}

float double_tap_zoom_target(const Node& node) {
    if (!node.zoomable()) {
        return node.zoom();
    }
    const float neutral = clamp_scroll_zoom(1.0f, node.min_zoom(), node.max_zoom());
    const float step =
        clamp_scroll_zoom(kScrollZoomDoubleTapStep, node.min_zoom(), node.max_zoom());
    return node.zoom() > neutral + kScrollZoomToggleEpsilon ? neutral : step;
}

bool start_scroll_zoom_animation(Node& node, float target_zoom, float focus_x, float focus_y,
                                 bool reduced_motion) {
    if (!node.zoomable()) {
        return false;
    }
    const float current = node.zoom() > 0.0f ? node.zoom() : 1.0f;
    const float target = clamp_scroll_zoom(target_zoom, node.min_zoom(), node.max_zoom());
    if (std::abs(target - current) <= kScrollZoomToggleEpsilon) {
        return false; // already at the requested bound: no motion, no fling catch
    }
    // The zoom owns the motion now: a fling anywhere up the chain and a pending smooth move on the
    // target would otherwise keep moving the offset the focal point is anchored against.
    stop_fling_chain(node);
    node.clear_scroll_animation();
    if (reduced_motion || kScrollZoomAnimationSeconds <= 0.0f) {
        node.clear_scroll_zoom_animation();
        return apply_scroll_zoom(node, target, focus_x, focus_y);
    }
    ScrollZoomAnimation animation;
    animation.from_zoom = current;
    animation.to_zoom = target;
    animation.focus_x = focus_x;
    animation.focus_y = focus_y;
    // The content point under the finger at the start. Every step scales this point rather than
    // re-deriving it from the previous step's clamped offset, so the end state equals a single
    // `scroll_zoom_about(current, target, focus)` request.
    animation.content_x = (focus_x + node.scroll_x()) / current;
    animation.content_y = (focus_y + node.scroll_y()) / current;
    animation.duration = kScrollZoomAnimationSeconds;
    return node.set_scroll_zoom_animation(animation);
}

bool advance_scroll_zoom_animation(Node& node, double dt, bool reduced_motion) {
    ScrollZoomAnimation animation = node.scroll_zoom_animation();
    if (!animation.active()) {
        return false;
    }
    if (!node.zoomable()) {
        node.clear_scroll_zoom_animation();
        return false;
    }
    if (reduced_motion) {
        node.clear_scroll_zoom_animation();
        (void)apply_scroll_zoom(node, animation.to_zoom, animation.focus_x, animation.focus_y);
        return false;
    }
    if (std::isfinite(dt) && dt > 0.0) {
        animation.elapsed =
            std::min(animation.duration, animation.elapsed + static_cast<float>(dt));
    }
    apply_zoom_state(node, animation_state(node, animation));
    if (animation.elapsed >= animation.duration) {
        node.clear_scroll_zoom_animation();
        return false;
    }
    node.set_scroll_zoom_animation(animation);
    return true;
}

std::size_t advance_scroll_zoom_animations(std::span<Node* const> nodes, double dt,
                                           bool reduced_motion) {
    std::size_t active = 0;
    for (Node* node : nodes) {
        if (node != nullptr && node->zoomable()) {
            active += advance_scroll_zoom_animation(*node, dt, reduced_motion) ? 1 : 0;
        }
    }
    return active;
}

} // namespace tessera::ui
