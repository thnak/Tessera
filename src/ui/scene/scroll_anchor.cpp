// SPDX-License-Identifier: MIT

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll_anchor.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui {
namespace {

// A sub-pixel threshold keeps arithmetic noise between passes from re-marking damage for an
// offset that did not visibly move.
constexpr float kAnchorEpsilon = 0.01f;

// The anchor among `parent`'s descendants: CSS Scroll Anchoring 1 takes the first node in tree
// order that is fully inside the viewport, and looks inside one that is only partly visible. `top`
// is the parent's content-space top and [`view_top`, `view_bottom`) the viewport in that space.
const Node* select_anchor(const Node& parent, float top, float view_top, float view_bottom,
                          float& anchor_top) noexcept {
    for (const auto& child : parent.live_children()) {
        // A child with `overflow-anchor: none` excludes its whole subtree.
        if (child->overflow_anchor() == OverflowAnchor::None) {
            continue;
        }
        const rhi::Rect& box = child->bounds();
        const float child_top = top + box.y;
        const float child_bottom = child_top + box.height;
        // Only content that intersects the viewport is eligible: a child entirely below it must
        // not become the anchor just because the visible content opted out.
        if (child->sticky()) {
            continue; // it moves with the scroll offset, so it cannot anchor it
        }
        if (!(box.height > 0.0f && child_top < view_bottom && child_bottom > view_top)) {
            continue;
        }
        const bool straddles = child_top < view_top || child_bottom > view_bottom;
        // A nested scroll container keeps its own content in place; it anchors as one box.
        if (straddles && !child->scrollable_x() && !child->scrollable_y()) {
            if (const Node* inner =
                    select_anchor(*child, child_top, view_top, view_bottom, anchor_top)) {
                return inner;
            }
        }
        anchor_top = child_top;
        return child.get();
    }
    return nullptr;
}

// The anchor's top in the container's content space, over the boxes as they are now.
float content_top(const Node& container, const Node& anchor) noexcept {
    float top = 0.0f;
    for (const Node* at = &anchor; at != nullptr && at != &container; at = at->parent()) {
        top += at->bounds().y;
    }
    return top;
}

} // namespace

ScrollAnchor probe_scroll_anchor(const Node& container) noexcept {
    if (!container.scrollable_y() || container.overflow_anchor() == OverflowAnchor::None) {
        return {};
    }
    // A virtual collection lays out only its realized window and keeps the offset relative to it:
    // rows move in that space whenever the window does, with nothing moving on screen. The
    // collection anchors itself by item key (virtualization-v1.md section 6).
    if (container.element_kind() == ElementKind::VirtualList ||
        container.element_kind() == ElementKind::VirtualGrid) {
        return {};
    }
    const float offset = container.scroll_y();
    if (!(offset > 0.0f)) {
        return {};
    }
    // The scrollport extent is the same one the clamp uses (`box - insets`). A zoomed container
    // scrolls in scaled units while its content boxes stay unscaled.
    const float viewport_height =
        std::max(0.0f, container.bounds().height - container.scrollport_top() -
                           container.scrollport_bottom());
    const float zoom = container.zoom();
    float top = 0.0f;
    const Node* anchor =
        select_anchor(container, 0.0f, offset / zoom, (offset + viewport_height) / zoom, top);
    if (anchor == nullptr) {
        return {};
    }
    return ScrollAnchor{anchor, top * zoom - offset};
}

void apply_scroll_anchor(Node& container, const ScrollAnchor& probe) {
    if (probe.node == nullptr) {
        return;
    }
    const float desired = content_top(container, *probe.node) * container.zoom() - probe.visual_y;
    if (!std::isfinite(desired) || std::fabs(desired - container.scroll_y()) <= kAnchorEpsilon) {
        return;
    }
    // Clamps to the scroll range `produce_scroll_content` just updated; Paint|Render only.
    (void)container.set_scroll_offset(container.scroll_x(), desired);
}

} // namespace tessera::ui
