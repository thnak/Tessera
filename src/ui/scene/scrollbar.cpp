// SPDX-License-Identifier: MIT
//
// Overlay scrollbar geometry and show / hold / fade state (docs/specs/interaction-defaults-v1.md
// section 7.4). Allocation-free, UI-thread only, no wall clock: the frame loop passes the tick
// duration, so the same dt sequence always produces the same opacity.

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scrollbar.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui {
namespace {

float thumb_length(float viewport, float content) {
    const float proportional = viewport * viewport / content;
    return std::clamp(proportional, std::min(kScrollbarMinThumb, viewport), viewport);
}

} // namespace

float scrollbar_thumb_width(const Node& node) {
    switch (node.scrollbar_look().width) {
    case ScrollbarWidth::None:
        return 0.0f;
    case ScrollbarWidth::Thin:
        return kScrollbarThinThumbWidth;
    case ScrollbarWidth::Auto:
        break;
    }
    return kScrollbarThumbWidth;
}

float scrollbar_hit_width(const Node& node) {
    switch (node.scrollbar_look().width) {
    case ScrollbarWidth::None:
        return 0.0f;
    case ScrollbarWidth::Thin:
        return kScrollbarThinHitWidth;
    case ScrollbarWidth::Auto:
        break;
    }
    return kScrollbarHitWidth;
}

std::optional<ScrollbarGeometry> scrollbar_geometry(const Node& node, ScrollbarAxis axis) {
    const bool vertical = axis == ScrollbarAxis::Vertical;
    if (!(vertical ? node.scrollable_y() : node.scrollable_x())) {
        return std::nullopt;
    }
    const float thumb_width = scrollbar_thumb_width(node);
    if (!(thumb_width > 0.0f)) {
        return std::nullopt; // scrollbar-width: none
    }
    const float hit_width = scrollbar_hit_width(node);
    const float max = vertical ? max_scroll_y(node) : max_scroll_x(node);
    const float viewport = vertical ? scrollport_height(node) : scrollport_width(node);
    // The thumb reflects the painted extent, so built-in zoom scales the content it measures.
    const float content = (vertical ? node.content_height() : node.content_width()) * node.zoom();
    if (!(max > 0.0f) || !(viewport > 0.0f) || !(content > 0.0f)) {
        return std::nullopt;
    }
    const float length = thumb_length(viewport, content);
    const float offset = vertical ? node.scroll_y() : node.scroll_x();
    const float travel = viewport - length;
    const float along = std::clamp(offset / max, 0.0f, 1.0f) * travel;

    const float port_left = node.scrollport_left();
    const float port_top = node.scrollport_top();
    const float port_width = scrollport_width(node);
    const float port_height = scrollport_height(node);
    ScrollbarGeometry geometry;
    if (vertical) {
        // The inline end: the right edge, or the left one in an RTL box.
        const bool rtl = node.scrollbar_look().rtl;
        const float right = port_left + port_width;
        const float thumb_x =
            rtl ? port_left + kScrollbarInset : right - kScrollbarInset - thumb_width;
        geometry.thumb = {thumb_x, port_top + along, thumb_width, length};
        geometry.track_hit = {rtl ? port_left : right - hit_width, port_top, hit_width,
                              port_height};
    } else {
        const float bottom = port_top + port_height;
        geometry.thumb = {port_left + along, bottom - kScrollbarInset - thumb_width, length,
                          thumb_width};
        geometry.track_hit = {port_left, bottom - hit_width, port_width, hit_width};
    }
    return geometry;
}

bool has_scrollbar(const Node& node) {
    return scrollbar_geometry(node, ScrollbarAxis::Vertical).has_value() ||
           scrollbar_geometry(node, ScrollbarAxis::Horizontal).has_value();
}

void reveal_scrollbar(Node& node) {
    if (!has_scrollbar(node)) {
        return;
    }
    node.set_scrollbar_state(1.0f, kScrollbarHold, node.scrollbar_held());
}

void hold_scrollbar(Node& node, bool held) {
    if (!has_scrollbar(node)) {
        return;
    }
    // Releasing restarts the countdown, so the thumb does not vanish the instant the pointer
    // leaves.
    node.set_scrollbar_state(1.0f, kScrollbarHold, held);
}

bool scroll_scrollbar_page(Node& node, ScrollbarAxis axis, int direction, bool smooth) {
    const bool vertical = axis == ScrollbarAxis::Vertical;
    const float page = (vertical ? scrollport_height(node) : scrollport_width(node)) *
                       kScrollbarPageFraction * (direction < 0 ? -1.0f : 1.0f);
    const float dx = vertical ? 0.0f : page;
    const float dy = vertical ? page : 0.0f;
    if (!smooth) {
        return scroll_by(node, dx, dy);
    }
    // Measure against where the container is heading, like a wheel notch.
    const bool moving = node.scroll_animation_active();
    const float base_x = moving ? node.scroll_animation_target_x() : node.scroll_x();
    const float base_y = moving ? node.scroll_animation_target_y() : node.scroll_y();
    const float next_x = std::clamp(base_x + dx, 0.0f, max_scroll_x(node));
    const float next_y = std::clamp(base_y + dy, 0.0f, max_scroll_y(node));
    if (next_x == base_x && next_y == base_y) {
        return false;
    }
    node.set_scroll_animation_target(next_x, next_y, kWheelSmoothTimeConstant, kWheelSmoothCap);
    return true;
}

bool advance_scrollbar(Node& node, double dt, bool reduced_motion) {
    const float alpha = node.scrollbar_alpha();
    if (!(alpha > 0.0f)) {
        return false;
    }
    if (!has_scrollbar(node)) {
        // The content shrank to fit: nothing to show, nothing to fade.
        node.set_scrollbar_state(0.0f, 0.0f, false);
        return false;
    }
    if (node.scrollbar_held()) {
        return true; // pinned by the pointer: no countdown, no fade
    }
    if (!std::isfinite(dt) || dt <= 0.0) {
        return true;
    }
    float hold = node.scrollbar_hold();
    if (hold > 0.0f) {
        hold -= static_cast<float>(dt);
        if (hold > 0.0f) {
            node.set_scrollbar_state(alpha, hold, false);
            return true;
        }
        // The countdown ended inside this step; the rest of the step already fades.
        dt = -static_cast<double>(hold);
        hold = 0.0f;
    }
    if (reduced_motion) {
        node.set_scrollbar_state(0.0f, 0.0f, false);
        return false;
    }
    const float next = alpha - static_cast<float>(dt) / kScrollbarFade;
    if (next <= 0.0f) {
        node.set_scrollbar_state(0.0f, 0.0f, false);
        return false;
    }
    node.set_scrollbar_state(next, 0.0f, false);
    return true;
}

std::size_t advance_scrollbars(Node& root, double dt, bool reduced_motion) {
    std::size_t active = advance_scrollbar(root, dt, reduced_motion) ? 1 : 0;
    for (const auto& child : root.children()) {
        active += advance_scrollbars(*child, dt, reduced_motion);
    }
    return active;
}

namespace {

void advance_activity_of(Node& node, double dt, bool reduced_motion, ScrollbarActivity& activity) {
    if (advance_scrollbar(node, dt, reduced_motion)) {
        const float hold = node.scrollbar_hold();
        if (node.scrollbar_held()) {
            ++activity.pinned;
        } else if (hold > 0.0f) {
            activity.next_hold = activity.holding == 0 ? hold : std::min(activity.next_hold, hold);
            ++activity.holding;
        } else {
            ++activity.fading;
        }
    }
}

void advance_activity(Node& node, double dt, bool reduced_motion, ScrollbarActivity& activity) {
    advance_activity_of(node, dt, reduced_motion, activity);
    for (const auto& child : node.children()) {
        advance_activity(*child, dt, reduced_motion, activity);
    }
}

} // namespace

ScrollbarActivity advance_scrollbars_activity(Node& root, double dt, bool reduced_motion) {
    ScrollbarActivity activity;
    advance_activity(root, dt, reduced_motion, activity);
    return activity;
}

ScrollbarActivity advance_scrollbars_activity(std::span<Node* const> nodes, double dt,
                                              bool reduced_motion) {
    ScrollbarActivity activity;
    for (Node* node : nodes) {
        advance_activity_of(*node, dt, reduced_motion, activity);
    }
    return activity;
}

} // namespace tessera::ui
