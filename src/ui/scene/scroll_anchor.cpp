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
    // Only a child that intersects the scrollport is eligible: one entirely below it must not
    // become the anchor just because the visible content opted out. The scrollport extent is the
    // same one the clamp uses (`box - insets`).
    const float viewport_height =
        std::max(0.0f, container.bounds().height - container.scrollport_top() -
                           container.scrollport_bottom());
    const float viewport_bottom = offset + viewport_height;
    for (const auto& child : container.live_children()) {
        // A child with `overflow-anchor: none` is not a candidate, per CSS Scroll Anchoring 1.
        if (child->overflow_anchor() == OverflowAnchor::None) {
            continue;
        }
        const rhi::Rect& box = child->bounds();
        if (box.height > 0.0f && box.y < viewport_bottom && box.y + box.height > offset) {
            return ScrollAnchor{child.get(), box.y - offset};
        }
    }
    return {};
}

void apply_scroll_anchor(Node& container, const ScrollAnchor& probe) {
    if (probe.node == nullptr) {
        return;
    }
    const float desired = probe.node->bounds().y - probe.visual_y;
    if (!std::isfinite(desired) || std::fabs(desired - container.scroll_y()) <= kAnchorEpsilon) {
        return;
    }
    // Clamps to the scroll range `produce_scroll_content` just updated; Paint|Render only.
    (void)container.set_scroll_offset(container.scroll_x(), desired);
}

} // namespace tessera::ui
