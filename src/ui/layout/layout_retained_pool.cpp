// SPDX-License-Identifier: MIT
//
// Storage for the retained Yoga tree's nodes (see `RetainedNodePool`): one slot holds a node core
// and its aux block, so creating a node costs one allocation (before, two: the 64-byte core and the
// 320-byte aux), and a node created from a recycled slot costs none, which a filter or a page
// change that swaps hundreds of rows per frame depends on.

#include "layout_retained.hpp"

#include <cstddef>
#include <memory>

namespace tessera::ui::layout::detail {

// The node first, its aux block after it: `static_cast` from the node reaches the slot.
struct RetainedNodePool::Slot : RetainedNode {
    RetainedAux storage;
};

RetainedNodePool::RetainedNodePool() = default;

RetainedNodePool::~RetainedNodePool() {
    // The tree's nodes were released (or are released by the caller's reset); what is left is the
    // free list.
    for (RetainedNode* node : free_) {
        delete static_cast<Slot*>(node);
    }
}

RetainedNode* RetainedNodePool::acquire() {
    // The core and the five groups are six consecutive lines, and the slot starts on one (the
    // groups are line-aligned, so `new` is the aligned form).
    static_assert(sizeof(Slot) == 6 * ::tessera::detail::kCacheLine &&
                      alignof(Slot) == ::tessera::detail::kCacheLine,
                  "a retained slot is the 64-byte core followed by the five groups");
    ++live_;
    if (!free_.empty()) {
        RetainedNode* const node = free_.back();
        free_.pop_back();
        return node;
    }
    auto* const slot = new Slot;
    slot->aux = &slot->storage;
    return slot;
}

void RetainedNodePool::release(RetainedNode* node) {
    --live_;
    if (free_.size() >= keep()) {
        delete static_cast<Slot*>(node);
        return;
    }
    node->node = nullptr;
    node->id = 0;
    node->children.clear();
    node->parent = nullptr;
    node->first_box = RetainedNode::kNoBox;
    node->box_count = 0;
    RetainedAux& aux = *node->aux;
    aux.walk = RetainedWalk{};
    aux.box = RetainedBox{};
    aux.text.order = 0;
    aux.text.desired_slot = UINT32_MAX;
    aux.text.text.clear();
    aux.text.pad_left = 0.0f;
    aux.text.pad_top = 0.0f;
    aux.text.pad_right = 0.0f;
    aux.text.pad_bottom = 0.0f;
    aux.text.parent_margins_digest = 0;
    aux.style = RetainedStyle{};
    aux.lists.desired.clear();
    aux.lists.source.clear();
    aux.lists.grid_input.reset();
    aux.lists.grid_signature = 0;
    free_.push_back(node);
}

void RetainedNodePool::trim() {
    const std::size_t limit = keep();
    while (free_.size() > limit) {
        delete static_cast<Slot*>(free_.back());
        free_.pop_back();
    }
}

} // namespace tessera::ui::layout::detail
