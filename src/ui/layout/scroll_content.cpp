// SPDX-License-Identifier: MIT

#include "scroll_content.hpp"

#include <algorithm>
#include <cstddef>

namespace tessera::ui::layout {
namespace {

struct Extent {
    float right = 0.0f;
    float bottom = 0.0f;

    void cover(float x, float y) noexcept {
        right = std::max(right, x);
        bottom = std::max(bottom, y);
    }
};

// As Chromium measures it: a child's box, plus the container's end padding and border when the
// child is in flow, and the boxes of descendants that overflow their parents, up to the first box
// that clips. Child margins are not part of a `LayoutBox`, so the last child's end margin is not
// counted.
Extent scrollable_overflow(const LayoutResult& result, std::size_t at) {
    const std::vector<LayoutBox>& boxes = result.boxes;
    const LayoutBox& container = boxes[at];
    Extent extent;
    const std::size_t end = std::min(boxes.size(), at + result.subtree_boxes[at]);
    for (std::size_t child = at + 1; child < end; child += result.subtree_boxes[child]) {
        const LayoutBox& box = boxes[child];
        const float right = box.bounds.x + box.bounds.width - container.bounds.x;
        const float bottom = box.bounds.y + box.bounds.height - container.bounds.y;
        extent.cover(right + (box.out_of_flow ? 0.0f : container.content_insets.right),
                     bottom + (box.out_of_flow ? 0.0f : container.content_insets.bottom));
        if (box.clips) {
            continue;
        }
        const std::size_t child_end = std::min(end, child + result.subtree_boxes[child]);
        for (std::size_t i = child + 1; i < child_end;) {
            const LayoutBox& deep = boxes[i];
            extent.cover(deep.bounds.x + deep.bounds.width - container.bounds.x,
                         deep.bounds.y + deep.bounds.height - container.bounds.y);
            i += deep.clips ? result.subtree_boxes[i] : 1;
        }
    }
    return extent;
}

} // namespace

// Only the `Scroll` element and a box that declares `overflow: auto|scroll` get it: a
// VirtualList/VirtualGrid owns its content size (its total extent, which its rows do not fill), and
// a node whose caller declared a size (the harness fixtures) keeps it. A CSS box is measured before
// it is scrollable: style sync turns its axes on after this layout pass.
void produce_scroll_content(Node& node, const LayoutResult& result, const LayoutBox& box) {
    const ElementKind kind = node.element_kind();
    const bool scrollable = node.scrollable_x() || node.scrollable_y();
    const bool from_css = box.scroll_container && (!scrollable || node.css_scrollable()) &&
                          kind != ElementKind::TextInput && kind != ElementKind::TextArea;
    if (!from_css && !(scrollable && kind == ElementKind::Scroll)) {
        return;
    }
    if (result.subtree_boxes.size() == result.boxes.size()) {
        const Extent extent =
            scrollable_overflow(result, static_cast<std::size_t>(&box - result.boxes.data()));
        node.set_content_size(extent.right, extent.bottom);
        return;
    }
    // A result without subtree counts (built by hand): the children's committed boxes are all
    // there is to read.
    Extent extent;
    for (const auto& child : node.live_children()) {
        const rhi::Rect& bounds = child->bounds();
        extent.cover(bounds.x + bounds.width, bounds.y + bounds.height);
    }
    node.set_content_size(extent.right, extent.bottom);
}

} // namespace tessera::ui::layout
