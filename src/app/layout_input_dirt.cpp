// SPDX-License-Identifier: MIT
//
// Which nodes carry layout-input dirt that no layout pass saw (layout_input_reuse.hpp).

#include "layout_input_reuse.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>

namespace tessera::app {

// Records, below `node`, which nodes carry input dirt of their own: a node with style or layout
// dirt is a root (its subtree is rebuilt whole), a node with only paint dirt (new text, say) is
// rebuilt alone. Ancestors join the path so the next pass reaches them. False when there are more
// roots than the tracking is worth, which makes the caller rebuild whole instead.
bool remember_input_dirt(const ui::Node& node, LayoutInputReuse& reuse) {
    if (!ui::has_any(node.subtree_dirty(), kInputDirt)) {
        return true;
    }
    if (ui::has_any(node.dirty(), kInputDirt)) {
        const auto remember = [&reuse](const ui::Node* member) {
            const auto& path = reuse.pending_path;
            if (std::find(path.begin(), path.end(), member) != path.end()) {
                return false;
            }
            reuse.pending_path.push_back(member);
            return true;
        };
        if (ui::has_any(node.dirty(), ui::Dirty::Style | ui::Dirty::Layout)) {
            reuse.pending_roots.push_back(&node);
        }
        // The path is closed upward, so the walk stops at the first ancestor already on it.
        for (const ui::Node* at = &node; at != nullptr && remember(at); at = at->parent()) {
        }
        if (reuse.pending_roots.size() > LayoutInputReuse::kMaxRoots ||
            reuse.pending_path.size() > LayoutInputReuse::kMaxPending) {
            return false;
        }
    }
    for (const auto& child : node.live_children()) {
        if (!remember_input_dirt(*child, reuse)) {
            return false;
        }
    }
    return true;
}

} // namespace tessera::app
