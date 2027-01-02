// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/scene/node_scroll.hpp"
#include "tessera/ui/scene/node_scroll_fx.hpp"
#include "tessera/ui/scene/node_types.hpp"

// Scroll surface of `ui::Node` (docs/specs/scroll-and-gestures-v1.md section 1; god-type audit
// section 3.1). The state is `NodeScroll` plus one packed byte of axis bits and style enums, both
// stored inline in `Node` (the byte is what lets the ten scroll floats fit inside
// `kNodeSizeBudget`); this base adds the setters and the damage each change implies. Toggling a
// scrollable axis or the insets marks Paint|Render: the paint clip and hit-testing clipping start
// or stop at this node even when the clamped offset stays the same.
//
// A data-free base of `Node`; see `NodeInteractionApi` for the layout reasoning. Bodies are in
// `node_scroll.cpp`, the reads in `node_scroll_api_inl.hpp`.
namespace tessera::ui {

namespace rhi = tessera::rendering::rhi;

class Node;

class NodeScrollApi {
public:
    void set_scrollable_x(bool scrollable);
    void set_scrollable_y(bool scrollable);
    [[nodiscard]] bool scrollable_x() const;
    [[nodiscard]] bool scrollable_y() const;
    void set_content_size(float width, float height);
    // Applies CSS `overflow: auto|scroll` per axis. A node already scrollable by other means (a
    // `Scroll` element, a virtual list) is left alone.
    void set_css_scroll(bool x, bool y);
    [[nodiscard]] bool css_scrollable() const;
    [[nodiscard]] float content_width() const;
    [[nodiscard]] float content_height() const;
    [[nodiscard]] float scroll_x() const;
    [[nodiscard]] float scroll_y() const;
    void set_scrollport_insets(float left, float top, float right, float bottom);
    [[nodiscard]] float scrollport_left() const;
    [[nodiscard]] float scrollport_top() const;
    [[nodiscard]] float scrollport_right() const;
    [[nodiscard]] float scrollport_bottom() const;
    [[nodiscard]] bool has_scrollport_insets() const;
    // Clamps to [0, max(0, content - viewport)] per scrollable axis, marks Paint|Render when the
    // value changes (never Layout), and returns whether it changed.
    bool set_scroll_offset(float x, float y);
    // Content-to-world transform: world_transform() * translation(-scroll). Children live in
    // content space, so this maps their coordinates to the scene.
    [[nodiscard]] rhi::Mat3 content_transform() const;

    // Scroll runtime style inputs (stylesheet-v1 section 11): policy inputs for the controller, not
    // paint-visible on their own, so setting one marks no dirty domain. The first move the policy
    // causes (a chained wheel, a smooth-scroll tick) marks Paint|Render through set_scroll_offset.
    // The smooth-scroll target is a plain clamped offset so retargeting never jumps.
    void set_scroll_behavior(ScrollBehavior behavior);
    [[nodiscard]] ScrollBehavior scroll_behavior() const;
    void set_overscroll_behavior(OverscrollBehavior behavior);
    [[nodiscard]] OverscrollBehavior overscroll_behavior() const;
    void set_overscroll_effect(OverscrollEffect effect);
    [[nodiscard]] OverscrollEffect overscroll_effect() const;
    // CSS Scroll Anchoring 1 (`overflow-anchor`, issue #1861). A policy input for the layout apply,
    // not paint-visible on its own, so a change marks no dirty domain. `Auto` is the default and
    // stores nothing; only `None` touches the scroll slot.
    void set_overflow_anchor(OverflowAnchor anchor);
    [[nodiscard]] OverflowAnchor overflow_anchor() const;

    // Built-in pinch zoom (docs/specs/scroll-and-gestures-v1.md section 5.4, issue #1861). A
    // zoomable container scrolls on both axes (pinch pans the scaled content in two dimensions),
    // so enabling it turns on `scrollable_x`/`scrollable_y` as well; disabling the zoom leaves the
    // axes enabled because the original axis value is not retained. The scale is clamped into
    // [min_zoom, max_zoom] and the stored offset is re-clamped whenever the effective content size
    // changes. Every change marks Paint|Render; layout is never affected (the transform scales the
    // laid-out content).
    void set_zoomable(bool zoomable);
    [[nodiscard]] bool zoomable() const;
    void set_zoom_limits(float min_zoom, float max_zoom);
    [[nodiscard]] float min_zoom() const;
    [[nodiscard]] float max_zoom() const;
    [[nodiscard]] float zoom() const;
    // Stores a clamped scale; no-op (false) on a container that is not zoomable.
    bool set_zoom(float zoom);
    // The built-in double-tap zoom animation (scroll_zoom.hpp owns the policy). Storing an active
    // animation joins the scroll registry and raises the activity epoch, so the frame loop starts
    // stepping it; a store that leaves the default allocates no zoom slot.
    [[nodiscard]] ScrollZoomAnimation scroll_zoom_animation() const;
    bool set_scroll_zoom_animation(const ScrollZoomAnimation& animation);
    void clear_scroll_zoom_animation();
    // A programmatic move passes no budget; a wheel move passes its cap (scroll.hpp).
    void set_scroll_animation_target(float x, float y, float budget = 0.0f);
    void set_scroll_animation_lead(float x, float y);
    [[nodiscard]] float scroll_animation_lead_x() const;
    [[nodiscard]] float scroll_animation_lead_y() const;
    void clear_scroll_animation();
    [[nodiscard]] bool scroll_animation_active() const;
    [[nodiscard]] float scroll_animation_target_x() const;
    [[nodiscard]] float scroll_animation_target_y() const;
    [[nodiscard]] float scroll_animation_budget() const;
    // Overlay scrollbar state (scrollbar.hpp owns the policy). A change of the opacity marks
    // Paint|Render; the hold countdown and the held flag are bookkeeping only.
    void set_scrollbar_state(float alpha, float hold, bool held);
    [[nodiscard]] float scrollbar_alpha() const;
    [[nodiscard]] float scrollbar_hold() const;
    [[nodiscard]] bool scrollbar_held() const;
    // The resolved `scrollbar-width` / `scrollbar-color` / direction. A change repaints the node
    // when it has a thumb to show; the default look on a node that never styled one stores nothing.
    void set_scrollbar_look(const ScrollbarLook& look);
    [[nodiscard]] ScrollbarLook scrollbar_look() const;
    // Overscroll and fling state (scroll_motion.hpp owns the policy). A change of the visual
    // overscroll marks Paint|Render; any non-rest state raises the scroll activity epoch so the
    // frame loop starts stepping it. A rest state on a node that never moved stores nothing.
    void set_scroll_motion(const ScrollMotion& motion);
    [[nodiscard]] ScrollMotion scroll_motion() const;

protected:
    NodeScrollApi() = default;
    ~NodeScrollApi() = default;

private:
    [[nodiscard]] Node& node() noexcept;
    [[nodiscard]] const Node& node() const noexcept;
};

} // namespace tessera::ui
