// SPDX-License-Identifier: MIT
//
// `NodeScroll` - the geometry half of one scene node's scroll state
// (docs/architecture/god-type-audit-v1.md section 3.1, slice 2): content size, scrollport insets,
// the clamped offset and the smooth-scroll target. The clamp arithmetic lives with the state it
// guards; the gesture policy stays in `src/ui/scene/scroll*.cpp`, and the `Node` forwarders at the
// bottom of this file own the scroll flags and turn every accepted change into Paint|Render marks.

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/node_scroll.hpp"
#include "tessera/ui/scene/scroll_registry.hpp"
#include "tessera/ui/scene/sticky.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>

namespace tessera::ui {
namespace {

std::atomic<std::uint64_t> g_scroll_offset_epoch{0};
std::atomic<std::uint64_t> g_scroll_activity_epoch{0};

// One scrollport inset: negative, NaN, and infinite values sanitize to 0 and the inset never takes
// more than the box extent left for it.
float clamp_inset(float value, float extent) {
    if (!std::isfinite(value)) {
        return 0.0f;
    }
    return std::clamp(value, 0.0f, std::max(0.0f, extent));
}

} // namespace

std::uint64_t scroll_offset_epoch() noexcept {
    return g_scroll_offset_epoch.load(std::memory_order_relaxed);
}

std::uint64_t scroll_activity_epoch() noexcept {
    return g_scroll_activity_epoch.load(std::memory_order_relaxed);
}

void NodeScroll::set_content_size(float width, float height) {
    content_width_ = std::max(0.0f, std::isfinite(width) ? width : 0.0f);
    content_height_ = std::max(0.0f, std::isfinite(height) ? height : 0.0f);
}

bool NodeScroll::set_scrollport_insets(float left, float top, float right, float bottom,
                                       float box_width, float box_height) {
    const float next_left = clamp_inset(left, box_width);
    const float next_top = clamp_inset(top, box_height);
    const float next_right = clamp_inset(right, box_width - next_left);
    const float next_bottom = clamp_inset(bottom, box_height - next_top);
    if (next_left == scrollport_left_ && next_top == scrollport_top_ &&
        next_right == scrollport_right_ && next_bottom == scrollport_bottom_) {
        return false;
    }
    scrollport_left_ = next_left;
    scrollport_top_ = next_top;
    scrollport_right_ = next_right;
    scrollport_bottom_ = next_bottom;
    return true;
}

void NodeScroll::reclamp_insets(float box_width, float box_height) {
    const float left = scrollport_left_;
    const float top = scrollport_top_;
    scrollport_left_ = clamp_inset(left, box_width);
    scrollport_top_ = clamp_inset(top, box_height);
    scrollport_right_ = clamp_inset(scrollport_right_, box_width - scrollport_left_);
    scrollport_bottom_ = clamp_inset(scrollport_bottom_, box_height - scrollport_top_);
}

bool NodeScroll::set_scroll_offset(float x, float y, float box_width, float box_height,
                                   bool scrollable_x, bool scrollable_y, float content_scale) {
    const float viewport_x = std::max(0.0f, box_width - scrollport_left_ - scrollport_right_);
    const float viewport_y = std::max(0.0f, box_height - scrollport_top_ - scrollport_bottom_);
    const float scale = std::isfinite(content_scale) && content_scale > 0.0f ? content_scale : 1.0f;
    const float max_x = scrollable_x ? std::max(0.0f, content_width_ * scale - viewport_x) : 0.0f;
    const float max_y = scrollable_y ? std::max(0.0f, content_height_ * scale - viewport_y) : 0.0f;
    const float next_x = std::clamp(std::isfinite(x) ? x : 0.0f, 0.0f, max_x);
    const float next_y = std::clamp(std::isfinite(y) ? y : 0.0f, 0.0f, max_y);
    if (next_x == scroll_x_ && next_y == scroll_y_) {
        return false;
    }
    scroll_x_ = next_x;
    scroll_y_ = next_y;
    return true;
}

void NodeScroll::set_animation_target(float x, float y, float budget) {
    animation_target_x_ = std::isfinite(x) ? x : 0.0f;
    animation_target_y_ = std::isfinite(y) ? y : 0.0f;
    animation_budget_ = std::isfinite(budget) && budget > 0.0f ? budget : 0.0f;
}

void NodeScroll::set_scrollbar(float alpha, float hold, bool held) {
    bar_alpha_ = std::isfinite(alpha) ? std::clamp(alpha, 0.0f, 1.0f) : 0.0f;
    bar_hold_ = std::isfinite(hold) ? std::max(0.0f, hold) : 0.0f;
    bar_held_ = held;
}

void NodeScroll::clear_animation() {
    animation_target_x_ = scroll_x_;
    animation_target_y_ = scroll_y_;
    animation_budget_ = 0.0f;
}

// --- Node forwarders ------------------------------------------------------------------------
//
// The public `Node` scroll surface did not move, so no call site changed. The configuration (axes
// and the resolved style enums) is `NodeScrollStyle`, one byte on the node's first cache line; the
// offset, insets and animation target are `NodeScroll`, on demand. The bodies here own the frame
// policy: which dirty domain a change raises.

void NodeScrollApi::set_scrollable_x(bool scrollable) {
    Node& self = node();
    if (!self.scroll_style_.set_scrollable_x(scrollable)) {
        return;
    }
    if (scrollable) {
        scroll_registry::note(self);
    }
    // The paint clip and hit-testing clipping start or stop at this node, so it is visible even
    // when the re-clamped offset stays at 0.
    self.mark_dirty(Dirty::Paint | Dirty::Render);
    set_scroll_offset(self.peek<NodeScroll>().scroll_x(), self.peek<NodeScroll>().scroll_y());
}

void NodeScrollApi::set_scrollable_y(bool scrollable) {
    Node& self = node();
    if (!self.scroll_style_.set_scrollable_y(scrollable)) {
        return;
    }
    if (scrollable) {
        scroll_registry::note(self);
    }
    self.mark_dirty(Dirty::Paint | Dirty::Render);
    set_scroll_offset(self.peek<NodeScroll>().scroll_x(), self.peek<NodeScroll>().scroll_y());
}

void NodeScrollApi::set_css_scroll(bool x, bool y) {
    Node& self = node();
    const bool owned_x = self.peek<NodeScroll>().css_scroll_x();
    const bool owned_y = self.peek<NodeScroll>().css_scroll_y();
    // Nothing of CSS's own and scrollable already: the axes belong to someone else.
    if (!owned_x && !owned_y && (scrollable_x() || scrollable_y())) {
        return;
    }
    // Only a change of the request acts, so a scroll lock that switched an axis off stays in force.
    if (x == owned_x && y == owned_y) {
        return;
    }
    self.slot<NodeScroll>().set_css_scroll(x, y);
    if (x != owned_x) {
        set_scrollable_x(x);
    }
    if (y != owned_y) {
        set_scrollable_y(y);
    }
}

void NodeScrollApi::set_content_size(float width, float height) {
    Node& self = node();
    const float next_width = std::max(0.0f, std::isfinite(width) ? width : 0.0f);
    const float next_height = std::max(0.0f, std::isfinite(height) ? height : 0.0f);
    if (self.peek<NodeScroll>().content_width() == next_width &&
        self.peek<NodeScroll>().content_height() == next_height) {
        return;
    }
    self.slot<NodeScroll>().set_content_size(width, height);
    // Clamping only; a content-size change is not itself a layout request.
    set_scroll_offset(self.peek<NodeScroll>().scroll_x(), self.peek<NodeScroll>().scroll_y());
}

void NodeScrollApi::set_scrollport_insets(float left, float top, float right, float bottom) {
    Node& self = node();
    if (!self.write_slot<NodeScroll>([&](NodeScroll& scroll) {
            return scroll.set_scrollport_insets(left, top, right, bottom, self.bounds_.width,
                                                self.bounds_.height);
        })) {
        return;
    }
    // The paint clip and the hit-test viewport shrink or grow with the insets; the clamp range
    // changes with the viewport, so re-clamp the stored offset (Paint|Render either way).
    self.mark_dirty(Dirty::Paint | Dirty::Render);
    if (!set_scroll_offset(self.peek<NodeScroll>().scroll_x(),
                           self.peek<NodeScroll>().scroll_y())) {
        sticky::scrolled(self); // same offset, different scrollport
    }
}

bool NodeScrollApi::set_scroll_offset(float x, float y) {
    Node& self = node();
    // On a node with no stored scroll slot the probe has no content size, so every request clamps
    // to 0 and nothing is stored.
    if (!self.write_slot<NodeScroll>([&](NodeScroll& scroll) {
            return scroll.set_scroll_offset(x, y, self.bounds_.width, self.bounds_.height,
                                            scrollable_x(), scrollable_y(), zoom());
        })) {
        return false;
    }
    // Scrolling moves content, never layout: repaint and re-render only.
    g_scroll_offset_epoch.fetch_add(1, std::memory_order_relaxed);
    self.mark_dirty(Dirty::Paint | Dirty::Render);
    sticky::scrolled(self);
    return true;
}

void NodeScrollApi::set_scroll_behavior(ScrollBehavior behavior) {
    // Policy input only: no paint/layout effect until a programmatic scroll animates an offset, and
    // that move marks Paint|Render through set_scroll_offset.
    node().scroll_style_.set_scroll_behavior(behavior);
}

void NodeScrollApi::set_overscroll_behavior(OverscrollBehavior behavior) {
    node().scroll_style_.set_overscroll_behavior(behavior);
}

void NodeScrollApi::set_overscroll_effect(OverscrollEffect effect) {
    node().scroll_style_.set_overscroll_effect(effect);
}

void NodeScrollApi::set_overflow_anchor(OverflowAnchor anchor) {
    Node& self = node();
    const bool disabled = anchor == OverflowAnchor::None;
    // The default is `auto`; a node that never opts out stores nothing (the absent slot answers
    // `anchoring_disabled() == false`), so applying the initial value allocates no scroll slot.
    if (self.peek<NodeScroll>().anchoring_disabled() == disabled) {
        return;
    }
    self.slot<NodeScroll>().set_anchoring_disabled(disabled);
}

void NodeScrollApi::set_zoomable(bool zoomable) {
    Node& self = node();
    if (!self.write_slot<NodeZoom>([&](NodeZoom& zoom) { return zoom.set_zoomable(zoomable); })) {
        return;
    }
    // Zoomed content pans in both directions: the pinch focal point can be anywhere, so a
    // zoomable container is a two-axis scroll container even when its `axis` prop names one axis.
    // The axis setters re-clamp the offset themselves.
    if (zoomable) {
        set_scrollable_x(true);
        set_scrollable_y(true);
    }
    self.mark_dirty(Dirty::Paint | Dirty::Render);
    // Disabling resets the scale to 1, which changes the effective content size and offset range.
    set_scroll_offset(self.peek<NodeScroll>().scroll_x(), self.peek<NodeScroll>().scroll_y());
}

void NodeScrollApi::set_zoom_limits(float min_zoom, float max_zoom) {
    Node& self = node();
    if (!self.write_slot<NodeZoom>(
            [&](NodeZoom& zoom) { return zoom.set_limits(min_zoom, max_zoom); })) {
        return;
    }
    // The stored scale may have been clamped into the new range; the content size (and therefore
    // the offset range) changed with it.
    self.mark_dirty(Dirty::Paint | Dirty::Render);
    set_scroll_offset(self.peek<NodeScroll>().scroll_x(), self.peek<NodeScroll>().scroll_y());
}

bool NodeScrollApi::set_zoom(float zoom) {
    Node& self = node();
    if (!self.write_slot<NodeZoom>([&](NodeZoom& slot) { return slot.set_zoom(zoom); })) {
        return false;
    }
    self.mark_dirty(Dirty::Paint | Dirty::Render);
    // Scaling changes the effective content size; keep the stored offset inside its range. A
    // focal-point zoom overwrites the offset immediately afterwards.
    set_scroll_offset(self.peek<NodeScroll>().scroll_x(), self.peek<NodeScroll>().scroll_y());
    return true;
}

ScrollZoomAnimation NodeScrollApi::scroll_zoom_animation() const {
    return node().peek<NodeZoom>().animation();
}

bool NodeScrollApi::set_scroll_zoom_animation(const ScrollZoomAnimation& animation) {
    Node& self = node();
    const bool was_active = self.peek<NodeZoom>().animation().active();
    if (!self.write_slot<NodeZoom>([&](NodeZoom& zoom) { return zoom.set_animation(animation); })) {
        return false;
    }
    // Only the transition to an active animation starts a frame walk: every step rewrites the
    // struct with a new `elapsed`, and re-raising the epoch there would defeat the parked-scroll
    // fast path one frame later.
    if (!was_active && animation.active()) {
        scroll_registry::note(self);
        g_scroll_activity_epoch.fetch_add(1, std::memory_order_relaxed);
    }
    return true;
}

void NodeScrollApi::clear_scroll_zoom_animation() {
    (void)set_scroll_zoom_animation(ScrollZoomAnimation{});
}

void NodeScrollApi::set_scroll_animation_target(float x, float y, float budget) {
    Node& self = node();
    NodeScroll& scroll = self.slot<NodeScroll>();
    // A wheel move that is not already running starts its lead at the offset; a notch that extends
    // one keeps the lead, which is what carries the velocity over.
    if (!self.hints_.scroll_animation_active() || scroll.animation_budget() <= 0.0f) {
        scroll.set_animation_lead(scroll.scroll_x(), scroll.scroll_y());
    }
    scroll.set_animation_target(x, y, budget);
    self.hints_.set_scroll_animation_active(true);
    scroll_registry::note(self);
    g_scroll_activity_epoch.fetch_add(1, std::memory_order_relaxed);
}

rhi::Mat3 NodeScrollApi::content_transform() const {
    const Node& self = node();
    const rhi::Mat3 content =
        rhi::Mat3::translation(-self.scroll_x_offset(), -self.scroll_y_offset());
    const float zoom = self.scroll_zoom_factor();
    // Content point p paints at `p * zoom - scroll`: the scale is about the container's content
    // origin, so the scrollport inset and the container's own box are not part of the transform.
    return self.world_transform() *
           (zoom == 1.0f ? content : content * rhi::Mat3::scale(zoom, zoom));
}

void NodeScrollApi::set_scrollbar_state(float alpha, float hold, bool held) {
    Node& self = node();
    const float before = self.peek<NodeScroll>().scrollbar_alpha();
    const bool was_held = self.peek<NodeScroll>().scrollbar_held();
    self.slot<NodeScroll>().set_scrollbar(alpha, hold, held);
    if (alpha > 0.0f || held) {
        scroll_registry::note(self);
    }
    // Showing the thumb, or a pointer pinning or releasing it, is what starts a hold: the fade
    // stepping down (alpha falling, held unchanged) is not.
    if (self.peek<NodeScroll>().scrollbar_alpha() > before || held != was_held) {
        g_scroll_activity_epoch.fetch_add(1, std::memory_order_relaxed);
    }
    // Only the thumb's opacity is visible; the countdown and the held flag repaint nothing.
    if (self.peek<NodeScroll>().scrollbar_alpha() != before) {
        self.mark_dirty(Dirty::Paint | Dirty::Render);
    }
}

void NodeScrollApi::set_scrollbar_look(const ScrollbarLook& look) {
    Node& self = node();
    if (!self.write_slot<NodeScrollFx>([&](NodeScrollFx& fx) { return fx.set_look(look); })) {
        return;
    }
    // The thumb repaints whenever it is on screen; one that is hidden has nothing to redraw.
    if (self.peek<NodeScroll>().scrollbar_alpha() > 0.0f) {
        self.mark_dirty(Dirty::Paint | Dirty::Render);
    }
}

void NodeScrollApi::set_scroll_motion(const ScrollMotion& motion) {
    Node& self = node();
    const float before_x = self.peek<NodeScrollFx>().motion().stretch[0];
    const float before_y = self.peek<NodeScrollFx>().motion().stretch[1];
    if (!self.write_slot<NodeScrollFx>([&](NodeScrollFx& fx) { return fx.set_motion(motion); })) {
        return;
    }
    if (!motion.at_rest()) {
        scroll_registry::note(self);
        g_scroll_activity_epoch.fetch_add(1, std::memory_order_relaxed);
    }
    if (motion.stretch[0] != before_x || motion.stretch[1] != before_y) {
        self.mark_dirty(Dirty::Paint | Dirty::Render);
    }
}

void NodeScrollApi::clear_scroll_animation() {
    Node& self = node();
    self.hints_.set_scroll_animation_active(false);
    if (NodeScroll* scroll = self.parts_->find<NodeScroll>()) {
        scroll->clear_animation();
    }
}

} // namespace tessera::ui
