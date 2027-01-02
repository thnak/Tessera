// SPDX-License-Identifier: MIT

#pragma once

// Inline half of `NodeScrollApi`. Included only by `node.hpp`, after `Node` is complete. Do not
// include this file directly.

namespace tessera::ui {

inline Node& NodeScrollApi::node() noexcept {
    return static_cast<Node&>(*this);
}
inline const Node& NodeScrollApi::node() const noexcept {
    return static_cast<const Node&>(*this);
}

inline bool NodeScrollApi::scrollable_x() const {
    return node().scroll_style_.scrollable_x();
}
inline bool NodeScrollApi::scrollable_y() const {
    return node().scroll_style_.scrollable_y();
}
inline float NodeScrollApi::content_width() const {
    return node().peek<NodeScroll>().content_width();
}
inline bool NodeScrollApi::css_scrollable() const {
    const NodeScroll& scroll = node().peek<NodeScroll>();
    return scroll.css_scroll_x() || scroll.css_scroll_y();
}

inline float NodeScrollApi::content_height() const {
    return node().peek<NodeScroll>().content_height();
}
inline float NodeScrollApi::scroll_x() const {
    return node().scroll_x_offset();
}
inline float NodeScrollApi::scroll_y() const {
    return node().scroll_y_offset();
}
inline float NodeScrollApi::scrollport_left() const {
    return node().peek<NodeScroll>().scrollport_left();
}
inline float NodeScrollApi::scrollport_top() const {
    return node().peek<NodeScroll>().scrollport_top();
}
inline float NodeScrollApi::scrollport_right() const {
    return node().peek<NodeScroll>().scrollport_right();
}
inline float NodeScrollApi::scrollport_bottom() const {
    return node().peek<NodeScroll>().scrollport_bottom();
}
inline bool NodeScrollApi::has_scrollport_insets() const {
    return node().peek<NodeScroll>().has_scrollport_insets();
}
inline ScrollBehavior NodeScrollApi::scroll_behavior() const {
    return node().scroll_style_.scroll_behavior();
}
inline OverscrollBehavior NodeScrollApi::overscroll_behavior() const {
    return node().scroll_style_.overscroll_behavior();
}
inline OverscrollEffect NodeScrollApi::overscroll_effect() const {
    return node().scroll_style_.overscroll_effect();
}
inline OverflowAnchor NodeScrollApi::overflow_anchor() const {
    return node().peek<NodeScroll>().anchoring_disabled() ? OverflowAnchor::None
                                                          : OverflowAnchor::Auto;
}
inline bool NodeScrollApi::zoomable() const {
    return node().peek<NodeZoom>().zoomable();
}
inline float NodeScrollApi::zoom() const {
    return node().scroll_zoom_factor();
}
inline float NodeScrollApi::min_zoom() const {
    return node().peek<NodeZoom>().min_zoom();
}
inline float NodeScrollApi::max_zoom() const {
    return node().peek<NodeZoom>().max_zoom();
}
inline bool NodeScrollApi::scroll_animation_active() const {
    return node().hints_.scroll_animation_active();
}
inline float NodeScrollApi::scroll_animation_target_x() const {
    return node().peek<NodeScroll>().animation_target_x();
}
inline float NodeScrollApi::scroll_animation_target_y() const {
    return node().peek<NodeScroll>().animation_target_y();
}
inline void NodeScrollApi::set_scroll_animation_lead(float x, float y) {
    node().slot<NodeScroll>().set_animation_lead(x, y);
}
inline float NodeScrollApi::scroll_animation_lead_x() const {
    return node().peek<NodeScroll>().animation_lead_x();
}
inline float NodeScrollApi::scroll_animation_lead_y() const {
    return node().peek<NodeScroll>().animation_lead_y();
}
inline float NodeScrollApi::scroll_animation_budget() const {
    return node().peek<NodeScroll>().animation_budget();
}
inline float NodeScrollApi::scrollbar_alpha() const {
    return node().peek<NodeScroll>().scrollbar_alpha();
}
inline float NodeScrollApi::scrollbar_hold() const {
    return node().peek<NodeScroll>().scrollbar_hold();
}
inline bool NodeScrollApi::scrollbar_held() const {
    return node().peek<NodeScroll>().scrollbar_held();
}
inline ScrollMotion NodeScrollApi::scroll_motion() const {
    return node().peek<NodeScrollFx>().motion();
}
inline ScrollbarLook NodeScrollApi::scrollbar_look() const {
    return node().peek<NodeScrollFx>().look();
}

} // namespace tessera::ui
