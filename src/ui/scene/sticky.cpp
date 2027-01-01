// SPDX-License-Identifier: MIT
//
// Horizontal `position: sticky`. A sticky node keeps the box layout gave it (the flow x) and adds a
// shift to it, so every reader of `bounds()` (paint, damage, hit testing, accessibility) sees the
// stuck position without knowing about stickiness. The shift is measured against the nearest
// ancestor that scrolls horizontally and never leaves the containing block: the nearest ancestor
// with an area, which skips `display: contents` component hosts (their boxes are empty).

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/sticky.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>

namespace tessera::ui {
namespace {

std::atomic<bool> g_has_sticky{false};

} // namespace

bool has_sticky_nodes() noexcept {
    return g_has_sticky.load(std::memory_order_relaxed);
}

bool NodeGeometryApi::sticky_x() const {
    const NodePlacement* placed = node().parts_->find<NodePlacement>();
    return placed != nullptr && placed->sticky_x();
}

void NodeGeometryApi::set_sticky_x(float left, float right) {
    Node& self = node();
    const bool wanted = !std::isnan(left) || !std::isnan(right);
    if (!wanted && !sticky_x()) {
        return;
    }
    NodePlacement& placed = self.slot<NodePlacement>();
    const bool was = placed.sticky_x();
    if (!placed.set_sticky_insets(left, right)) {
        return;
    }
    if (!was) {
        placed.set_sticky_position(self.bounds_.x, 0.0f);
        g_has_sticky.store(true, std::memory_order_relaxed);
    }
    if (!wanted) {
        self.bounds_.x = placed.sticky_flow_x();
        placed.set_sticky_position(self.bounds_.x, 0.0f);
        self.mark_dirty(Dirty::Paint | Dirty::Render);
        return;
    }
    resolve_sticky();
}

void NodeGeometryApi::resolve_sticky() {
    Node& self = node();
    NodePlacement* placed = self.parts_->find<NodePlacement>();
    if (placed == nullptr || !placed->sticky_x()) {
        return;
    }
    const float flow_x = placed->sticky_flow_x();
    // The flow position in the scroller's content, and inside the containing block.
    float content_x = flow_x;
    float block_x = flow_x;
    const Node* block = nullptr;
    const Node* scroller = self.parent();
    for (; scroller != nullptr; scroller = scroller->parent()) {
        const rhi::Rect& box = scroller->bounds();
        if (block == nullptr) {
            if (box.width > 0.0f && box.height > 0.0f) {
                block = scroller;
            } else {
                block_x += box.x;
            }
        }
        if (scroller->scrollable_x()) {
            break;
        }
        content_x += box.x;
    }
    float shift = 0.0f;
    if (scroller != nullptr) {
        const float width = self.bounds_.width;
        const float visible = content_x - scroller->scroll_x();
        const float port_left = scroller->scrollport_left();
        const float port_right = scroller->bounds().width - scroller->scrollport_right();
        // Right first: when both thresholds cannot hold, `left` wins (CSS Positioned Layout 3).
        if (!std::isnan(placed->sticky_right())) {
            shift = std::min(0.0f, port_right - placed->sticky_right() - visible - width);
        }
        if (!std::isnan(placed->sticky_left())) {
            shift = std::max(shift, port_left + placed->sticky_left() - visible);
        }
        if (block != nullptr) {
            shift = std::clamp(shift, std::min(0.0f, -block_x),
                               std::max(0.0f, block->bounds().width - block_x - width));
        }
    }
    placed->set_sticky_position(flow_x, shift);
    if (self.bounds_.x != flow_x + shift) {
        self.bounds_.x = flow_x + shift;
        self.mark_dirty(Dirty::Paint | Dirty::Render);
    }
}

void resolve_sticky_subtree(Node& root) {
    root.resolve_sticky();
    for (const auto& child : root.live_children()) {
        resolve_sticky_subtree(*child);
    }
}

} // namespace tessera::ui
