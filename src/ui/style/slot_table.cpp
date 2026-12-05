// SPDX-License-Identifier: MIT

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/slot_table.hpp"

namespace tessera::ui::style {

std::size_t SlotTable::add(const Node& node, std::size_t parent) {
    nodes_.push_back(&node);
    parent_.push_back(parent);
    serial_.push_back(node.serial());
    live_.push_back(1);
    children_.emplace_back();
    mark_.push_back(0);
    const std::size_t slot = nodes_.size() - 1;
    if (index_built_) {
        index_.set(&node, slot);
    }
    return slot;
}

bool SlotTable::retire(std::size_t slot) {
    if (live_[slot] == 0) {
        return false;
    }
    live_[slot] = 0;
    ++dead_;
    if (index_built_) {
        index_.erase_if(nodes_[slot], slot);
    }
    nodes_[slot] = nullptr;
    return true;
}

std::size_t SlotTable::find(const Node* node) const {
    if (!index_built_) {
        index_.reserve(nodes_.size());
        for (std::size_t slot = 0; slot < nodes_.size(); ++slot) {
            if (live_[slot] != 0) {
                index_.set(nodes_[slot], slot);
            }
        }
        index_built_ = true;
    }
    return index_.get(node);
}

std::size_t SlotTable::of(const Node& node) const {
    if (cursor_ < nodes_.size() && nodes_[cursor_] == &node) {
        return cursor_;
    }
    // The node a walk just resolved or viewed (its view is read next to its style).
    if (cursor_ > 0 && cursor_ <= nodes_.size() && nodes_[cursor_ - 1] == &node) {
        return cursor_ - 1;
    }
    return find(&node);
}

} // namespace tessera::ui::style
