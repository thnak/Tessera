// SPDX-License-Identifier: MIT
//
// Which nodes are a flex container's items, in CSS `order`, with `display: contents` flattened.

#include "context/flex_internal.hpp"

#include <cstddef>
#include <vector>

namespace tessera::ui::layout::ctx::flex_detail {

namespace {

// Stable insertion sort of a node's direct children by CSS `order`, no allocation.
void sort_children_by_order(std::vector<LayoutNode*>& list) noexcept {
    for (std::size_t i = 1; i < list.size(); ++i) {
        LayoutNode* const key = list[i];
        const int key_order = key->style.order;
        std::size_t j = i;
        while (j > 0 && list[j - 1]->style.order > key_order) {
            list[j] = list[j - 1];
            --j;
        }
        list[j] = key;
    }
}

void append_contents_items(LayoutNode& contents, std::vector<LayoutNode*>& out) {
    contents.items.clear();
    contents.items.reserve(contents.children.size());
    for (LayoutNode* const child : contents.children) {
        contents.items.push_back(child);
    }
    sort_children_by_order(contents.items);
    for (LayoutNode* const child : contents.items) {
        if (child->is_out_of_flow()) {
            continue;
        }
        if (child->style.contents) {
            append_contents_items(*child, out);
        } else {
            out.push_back(child);
        }
    }
}

} // namespace

void collect_layout_items(LayoutNode& node) {
    node.line.clear();
    node.line.reserve(node.children.size());
    for (LayoutNode* const child : node.children) {
        node.line.push_back(child);
    }
    sort_children_by_order(node.line);
    node.items.clear();
    node.items.reserve(node.line.size());
    for (LayoutNode* const child : node.line) {
        if (child->is_out_of_flow()) {
            continue;
        }
        if (child->style.contents) {
            append_contents_items(*child, node.items);
        } else {
            node.items.push_back(child);
        }
    }
}

} // namespace tessera::ui::layout::ctx::flex_detail
