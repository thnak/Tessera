// SPDX-License-Identifier: MIT

#include "tessera/ui/scene/dirty_pass.hpp"
#include "tessera/ui/scene/node.hpp"

#include <stdexcept>

namespace tessera::ui {

DirtyPass::DirtyPass(std::size_t max_nodes)
    : max_nodes_(max_nodes) {
    if (max_nodes_ == 0) {
        throw std::invalid_argument("dirty pass max_nodes must be greater than zero");
    }
    nodes_.reserve(max_nodes_);
}

void DirtyPass::collect(Node& root, Dirty domain) {
    reset();
    if (domain != Dirty::Clean) {
        visit(root, domain);
    }
}

void DirtyPass::clear(Node& root, Dirty domain) {
    reset();
    if (domain != Dirty::Clean) {
        root.clear_subtree_dirty(domain);
    }
}

void DirtyPass::reset() {
    nodes_.clear();
    overflowed_ = false;
}

void DirtyPass::visit(Node& node, Dirty domain) {
    if (!has_any(node.subtree_dirty(), domain)) {
        return;
    }
    if (has_any(node.dirty(), domain)) {
        if (nodes_.size() >= max_nodes_) {
            overflowed_ = true;
            return;
        }
        nodes_.push_back(DirtyNode{&node, node.dirty() & domain});
    }
    // A wide parent lists the children that can be dirty, so a hover at 3,000 rows reads the one
    // row and not all of them.
    WideChildren wide;
    if (node.wide_children(wide)) {
        const auto& children = node.children();
        for (const std::uint32_t position : wide.dirty) {
            if (position < children.size()) {
                visit(*children[position], domain);
            }
        }
        return;
    }
    for (const auto& child : node.live_children()) {
        visit(*child, domain);
    }
}

} // namespace tessera::ui
