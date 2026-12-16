// SPDX-License-Identifier: MIT

#include "parity_builders.hpp"

#include <unordered_set>

namespace tessera::layout_parity {

namespace {

void collect_explicit(const ui::layout::LayoutInput& node,
                      std::unordered_set<std::uint64_t>& used) {
    if (node.id != 0) {
        used.insert(node.id);
    }
    for (const ui::layout::LayoutInput& child : node.children) {
        collect_explicit(child, used);
    }
}

void number(ui::layout::LayoutInput& node, const std::unordered_set<std::uint64_t>& used,
            std::uint64_t& next) {
    if (node.id == 0) {
        while (used.contains(next)) {
            ++next;
        }
        node.id = next++;
    }
    for (ui::layout::LayoutInput& child : node.children) {
        number(child, used, next);
    }
}

} // namespace

ui::layout::LayoutInput finish_ids(ui::layout::LayoutInput root) {
    std::unordered_set<std::uint64_t> used;
    collect_explicit(root, used);
    std::uint64_t next = 1;
    number(root, used, next);
    return root;
}

} // namespace tessera::layout_parity
