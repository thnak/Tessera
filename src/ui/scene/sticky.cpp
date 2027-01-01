// SPDX-License-Identifier: MIT
//
// The thread's sticky nodes (include/tessera/ui/scene/sticky.hpp).

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/sticky.hpp"

#include <algorithm>
#include <cstddef>
#include <unordered_map>
#include <utility>
#include <vector>

namespace tessera::ui::sticky {
namespace {

// The insets of each sticky node. A grid can hold thousands, so lookups are hashed.
thread_local std::unordered_map<const Node*, std::pair<Node*, Insets>> g_entries;

const Node* scroll_container(const Node& node, bool horizontal) noexcept {
    for (const Node* at = node.parent(); at != nullptr; at = at->parent()) {
        if (horizontal ? at->scrollable_x() : at->scrollable_y()) {
            return at;
        }
    }
    return nullptr;
}

int depth_of(const Node& node) noexcept {
    int depth = 0;
    for (const Node* at = node.parent(); at != nullptr; at = at->parent()) {
        ++depth;
    }
    return depth;
}

// The nearest ancestor with an area (a component host has none), else the parent.
const Node* containing_block(const Node& node) noexcept {
    for (const Node* at = node.parent(); at != nullptr; at = at->parent()) {
        if (at->bounds().width > 0.0f && at->bounds().height > 0.0f) {
            return at;
        }
    }
    return node.parent();
}

// One axis of a node's geometry, in the content space of the scroller of that axis.
struct Span {
    float start = 0.0f;       // the flow position
    float block_start = 0.0f; // the containing block's content box
    float block_end = 0.0f;
};

Span span_of(const Node& node, const Node& scroller, const Node& block, bool horizontal,
             float flow) noexcept {
    const auto along = [horizontal](const rhi::Rect& box) { return horizontal ? box.x : box.y; };
    // The offset of `node`'s parent space from `to`'s box.
    const auto offset_to = [&](const Node& to) {
        float sum = 0.0f;
        for (const Node* at = node.parent(); at != nullptr && at != &to; at = at->parent()) {
            sum += along(at->bounds());
        }
        return sum;
    };
    const float parent_offset = offset_to(scroller);
    const float block_origin = parent_offset - offset_to(block);
    const float box = horizontal ? block.bounds().width : block.bounds().height;
    const float before = horizontal ? block.used_content_left() : block.used_content_top();
    float size = horizontal ? block.used_content_width() : block.used_content_height();
    if (&block == &scroller) {
        // A scroll container's content box spans its whole scrollable content.
        const float after = size > 0.0f ? std::max(0.0f, box - before - size) : 0.0f;
        const float content = horizontal ? block.content_width() : block.content_height();
        size = std::max(box, content) - before - after;
    } else if (size <= 0.0f) {
        size = box; // no layout facts (a hand-built scene): the block's box
    }
    return Span{parent_offset + flow, block_origin + before, block_origin + before + size};
}

// One axis, in the scroll container's content coordinates. The start inset wins over the end inset
// when the box is larger than the room between them (CSS Positioned Layout), and the containing
// block limits how far the box can travel either way.
float axis_shift(float start, float size, float view_start, float view_end,
                 const std::optional<Inset>& inset_start, const std::optional<Inset>& inset_end,
                 float block_start, float block_end) noexcept {
    const float extent = view_end - view_start;
    const auto px = [extent](const Inset& inset) {
        return inset.percent ? inset.value * extent / 100.0f : inset.value;
    };
    float shift = 0.0f;
    if (inset_end) {
        shift = std::min(0.0f, view_end - px(*inset_end) - size - start);
    }
    if (inset_start) {
        shift = std::max(shift, view_start + px(*inset_start) - start);
    }
    if (shift > 0.0f) {
        return std::min(shift, std::max(0.0f, block_end - start - size));
    }
    return std::max(shift, std::min(0.0f, block_start - start));
}

void update(Node& node, const Insets& insets) {
    const rhi::Rect box = node.bounds();
    const float flow_x = box.x - node.sticky_shift_x();
    const float flow_y = box.y - node.sticky_shift_y();
    float shift_x = 0.0f;
    float shift_y = 0.0f;
    if (const Node* scroller = scroll_container(node, true)) {
        const Span span = span_of(node, *scroller, *containing_block(node), true, flow_x);
        const float zoom = scroller->zoom() > 0.0f ? scroller->zoom() : 1.0f;
        const float view = (scroller->scroll_x() + scroller->scrollport_left()) / zoom;
        shift_x = axis_shift(span.start, box.width, view, view + scrollport_width(*scroller) / zoom,
                             insets.left, insets.right, span.block_start, span.block_end);
    }
    if (const Node* scroller = scroll_container(node, false)) {
        const Span span = span_of(node, *scroller, *containing_block(node), false, flow_y);
        const float zoom = scroller->zoom() > 0.0f ? scroller->zoom() : 1.0f;
        const float view = (scroller->scroll_y() + scroller->scrollport_top()) / zoom;
        shift_y =
            axis_shift(span.start, box.height, view, view + scrollport_height(*scroller) / zoom,
                       insets.top, insets.bottom, span.block_start, span.block_end);
    }
    node.set_sticky_shift(shift_x, shift_y);
    // Marks Paint|Render only when the box moved, so a resting scene stays clean.
    node.set_bounds(rhi::Rect{flow_x, flow_y, box.width, box.height});
}

// Updates the entries `wanted` accepts, outermost first: an inner sticky box is placed inside its
// ancestor's final position.
template<class Wanted> void update_matching(Wanted&& wanted) {
    if (g_entries.empty()) {
        return;
    }
    // Reused across calls so a steady scroll allocates nothing. Moved out while in use: moving a
    // box can clamp a sticky scroller's offset, which re-enters this function.
    thread_local std::vector<std::pair<int, Node*>> scratch;
    std::vector<std::pair<int, Node*>> order = std::move(scratch);
    order.clear();
    for (const auto& [key, entry] : g_entries) {
        if (wanted(*key)) {
            order.emplace_back(depth_of(*key), entry.first);
        }
    }
    std::sort(order.begin(), order.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& item : order) {
        if (const auto found = g_entries.find(item.second); found != g_entries.end()) {
            update(*item.second, found->second.second);
        }
    }
    scratch = std::move(order);
}

} // namespace

bool set(Node& node, const std::optional<Insets>& insets) {
    if (!insets && !node.sticky()) {
        return false; // the common case, answered without a search
    }
    const auto found = g_entries.find(&node);
    if (!insets) {
        if (found == g_entries.end()) {
            return false; // a component host lifted by the style sync, not a sticky box itself
        }
        const rhi::Rect box = node.bounds();
        const rhi::Rect flow{box.x - node.sticky_shift_x(), box.y - node.sticky_shift_y(),
                             box.width, box.height};
        g_entries.erase(found);
        node.set_sticky_shift(0.0f, 0.0f);
        node.set_bounds(flow);
        node.set_sticky(false);
        return true;
    }
    if (found == g_entries.end()) {
        node.set_sticky(true);
        g_entries.emplace(&node, std::pair{&node, *insets});
    } else if (found->second.second == *insets) {
        return false;
    } else {
        found->second.second = *insets;
    }
    update(node, *insets);
    return true;
}

void update_under(const Node& root) {
    update_matching([&root](const Node& node) {
        for (const Node* at = &node; at != nullptr; at = at->parent()) {
            if (at == &root) {
                return true;
            }
        }
        return false;
    });
}

void scrolled(const Node& container) {
    update_matching([&container](const Node& node) {
        return scroll_container(node, true) == &container ||
               scroll_container(node, false) == &container;
    });
}

void forget(const Node* node) noexcept {
    if (!g_entries.empty()) {
        g_entries.erase(node);
    }
}

std::size_t size() noexcept {
    return g_entries.size();
}

} // namespace tessera::ui::sticky

namespace tessera::ui {

void NodeGeometryApi::set_sticky_shift(float x, float y) {
    Node& self = node();
    if (NodePlacement* placed = self.parts_->find<NodePlacement>()) {
        placed->set_sticky_shift(x, y);
    }
}

void NodeGeometryApi::set_sticky(bool sticky) {
    Node& self = node();
    const bool changed = self.write_slot<NodePlacement>(
        [&](NodePlacement& placement) { return placement.set_sticky(sticky); });
    if (!changed) {
        return;
    }
    self.hints_.set_has_z_index(sticky || self.peek<NodePlacement>().z_index() != 0);
    self.mark_dirty(Dirty::Paint | Dirty::Render);
}

} // namespace tessera::ui
