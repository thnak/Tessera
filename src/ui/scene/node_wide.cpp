// SPDX-License-Identifier: MIT

// The wide-parent side table's half of `ui::Node` (include/tessera/ui/scene/wide_children.hpp):
// the entry lookup, the dirty-child registration and the insert bookkeeping. Split out of node.cpp,
// which is at its size budget.

#include "tessera/ui/scene/node.hpp"
#include "wide_table.hpp"

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace tessera::ui {

wide::WideEntry* Node::wide_entry() const {
    if (children_.size() < kWideChildren || hints_.parked()) {
        return nullptr;
    }
    if (wide::WideEntry* entry = wide::wide_find(this)) {
        return entry;
    }
    // A scene handed to another thread, or an entry that predates this node's address: rebuild from
    // the children, which hold the truth.
    std::vector<std::uint32_t> dirty;
    for (std::size_t index = 0; index < children_.size(); ++index) {
        if (children_[index]->subtree_dirty_ != Dirty::Clean) {
            dirty.push_back(static_cast<std::uint32_t>(index));
        }
    }
    return &wide::wide_reset(this, std::move(dirty));
}

bool Node::wide_children(WideChildren& out) const {
    const wide::WideEntry* entry = wide_entry();
    if (entry == nullptr) {
        return false;
    }
    out.dirty = entry->dirty;
    out.pinned = entry->pinned;
    out.y_min = entry->y_min;
    out.y_max = entry->y_max;
    return true;
}

void Node::track_dirty_child(const Node& child) {
    if (children_.size() < kWideChildren) {
        return;
    }
    // `wide_entry()` returns null for a parked node, which lists nothing: its children are not
    // visited and `unpark` marks them all.
    wide::WideEntry* entry = wide_entry();
    if (entry == nullptr) {
        return;
    }
    // Marks usually arrive in child order, so the last position (or the next one) is the answer.
    std::size_t position = children_.size();
    for (const std::size_t guess :
         {static_cast<std::size_t>(entry->hint), static_cast<std::size_t>(entry->hint) + 1}) {
        if (guess < children_.size() && children_[guess].get() == &child) {
            position = guess;
            break;
        }
    }
    if (position == children_.size()) {
        for (std::size_t index = children_.size(); index-- > 0;) {
            if (children_[index].get() == &child) {
                position = index;
                break;
            }
        }
    }
    if (position == children_.size()) {
        return; // not a child of this node (a node being attached)
    }
    entry->hint = static_cast<std::uint32_t>(position);
    wide::wide_add_dirty(*entry, static_cast<std::uint32_t>(position));
}

void Node::wide_after_insert(std::size_t at) {
    const std::size_t count = children_.size();
    if (count < kWideChildren) {
        return;
    }
    if (count == kWideChildren) {
        wide::wide_erase(this);
        (void)wide_entry(); // builds from the children, the new one included
        return;
    }
    wide::WideEntry* entry = hints_.parked() ? nullptr : wide::wide_find(this);
    if (entry == nullptr) {
        wide::wide_erase(this);
        (void)wide_entry();
        return;
    }
    wide::wide_shift_insert(*entry, static_cast<std::uint32_t>(at));
    if (children_[at]->subtree_dirty_ != Dirty::Clean) {
        wide::wide_add_dirty(*entry, static_cast<std::uint32_t>(at));
    }
}

} // namespace tessera::ui
