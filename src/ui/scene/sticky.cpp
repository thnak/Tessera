// SPDX-License-Identifier: MIT
//
// The thread's sticky nodes (include/tessera/ui/scene/sticky.hpp).

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/sticky.hpp"

#include <algorithm>
#include <cstddef>
#include <utility>
#include <vector>

namespace tessera::ui::sticky {
namespace {

struct Entry {
    Node* node = nullptr;
    Insets insets;
    // How far the node's box currently sits from where layout put it.
    float shift_x = 0.0f;
    float shift_y = 0.0f;
};

thread_local std::vector<Entry> g_entries;

Entry* find(const Node* node) noexcept {
    const auto found = std::find_if(g_entries.begin(), g_entries.end(),
                                    [node](const Entry& entry) { return entry.node == node; });
    return found == g_entries.end() ? nullptr : &*found;
}

const Node* scroll_container(const Node& node) noexcept {
    for (const Node* at = node.parent(); at != nullptr; at = at->parent()) {
        if (at->scrollable_x() || at->scrollable_y()) {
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

void update(Entry& entry) {
    Node& node = *entry.node;
    const rhi::Rect box = node.bounds();
    const float flow_x = box.x - entry.shift_x;
    const float flow_y = box.y - entry.shift_y;
    float shift_x = 0.0f;
    float shift_y = 0.0f;
    if (const Node* scroller = scroll_container(node)) {
        const Node& parent = *node.parent();
        // The parent's origin in the scroller's content space.
        float origin_x = 0.0f;
        float origin_y = 0.0f;
        for (const Node* at = &parent; at != scroller; at = at->parent()) {
            origin_x += at->bounds().x;
            origin_y += at->bounds().y;
        }
        // The containing block: the parent's content box. A scroll container's own content box
        // spans its whole scrollable content, not just the visible part.
        const float left = parent.used_content_left();
        const float top = parent.used_content_top();
        float width = parent.used_content_width();
        float height = parent.used_content_height();
        if (&parent == scroller) {
            const float pad_right =
                width > 0.0f ? std::max(0.0f, parent.bounds().width - left - width) : 0.0f;
            const float pad_bottom =
                height > 0.0f ? std::max(0.0f, parent.bounds().height - top - height) : 0.0f;
            width = std::max(parent.bounds().width, parent.content_width()) - left - pad_right;
            height = std::max(parent.bounds().height, parent.content_height()) - top - pad_bottom;
        } else if (width <= 0.0f || height <= 0.0f) {
            // No layout facts (a hand-built scene): the parent's box.
            width = parent.bounds().width;
            height = parent.bounds().height;
        }
        const float zoom = scroller->zoom() > 0.0f ? scroller->zoom() : 1.0f;
        if (scroller->scrollable_y()) {
            const float view = (scroller->scroll_y() + scroller->scrollport_top()) / zoom;
            shift_y = axis_shift(origin_y + flow_y, box.height, view,
                                 view + scrollport_height(*scroller) / zoom, entry.insets.top,
                                 entry.insets.bottom, origin_y + top, origin_y + top + height);
        }
        if (scroller->scrollable_x()) {
            const float view = (scroller->scroll_x() + scroller->scrollport_left()) / zoom;
            shift_x = axis_shift(origin_x + flow_x, box.width, view,
                                 view + scrollport_width(*scroller) / zoom, entry.insets.left,
                                 entry.insets.right, origin_x + left, origin_x + left + width);
        }
    }
    entry.shift_x = shift_x;
    entry.shift_y = shift_y;
    // Marks Paint|Render only when the box moved, so a resting scene stays clean.
    node.set_bounds(rhi::Rect{flow_x + shift_x, flow_y + shift_y, box.width, box.height});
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
    for (const Entry& entry : g_entries) {
        if (wanted(*entry.node)) {
            order.emplace_back(depth_of(*entry.node), entry.node);
        }
    }
    std::sort(order.begin(), order.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& item : order) {
        if (Entry* entry = find(item.second)) {
            update(*entry);
        }
    }
    scratch = std::move(order);
}

} // namespace

bool set(Node& node, const std::optional<Insets>& insets) {
    if (!insets && !node.sticky()) {
        return false; // the common case, answered without a search
    }
    Entry* entry = find(&node);
    if (!insets) {
        if (entry != nullptr) {
            const rhi::Rect box = node.bounds();
            node.set_bounds(
                rhi::Rect{box.x - entry->shift_x, box.y - entry->shift_y, box.width, box.height});
            forget(&node);
        }
        node.set_sticky(false);
        return true;
    }
    if (entry == nullptr) {
        node.set_sticky(true);
        g_entries.push_back(Entry{&node, *insets});
        entry = &g_entries.back();
    } else if (entry->insets == *insets) {
        return false;
    } else {
        entry->insets = *insets;
    }
    update(*entry);
    return true;
}

void layout_wrote(const Node& node) noexcept {
    if (Entry* entry = find(&node)) {
        entry->shift_x = 0.0f;
        entry->shift_y = 0.0f;
    }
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
    update_matching(
        [&container](const Node& node) { return scroll_container(node) == &container; });
}

void forget(const Node* node) noexcept {
    std::erase_if(g_entries, [node](const Entry& entry) { return entry.node == node; });
}

std::size_t size() noexcept {
    return g_entries.size();
}

} // namespace tessera::ui::sticky
