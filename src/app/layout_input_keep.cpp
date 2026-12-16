// SPDX-License-Identifier: MIT
//
// Which retained layout inputs a pass may keep (issue #735). Split out of host_layout_gate.cpp,
// which is at its size budget. The rules are the gate's: an input is kept only when nothing that
// reaches it is dirty, so a wrong "keep" is impossible by construction.

#include "layout_input_reuse.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cstddef>

namespace tessera::app {

namespace {

// True when the retained input carries no text payload: nothing a Text node's paint data feeds into
// the layout input (the text, the wrap flag, the size runs, the list-marker indent) is set.
bool input_has_no_text(const ui::layout::LayoutInput& input) {
    return input.text().empty() && !input.text_wrap() && input.text_indent_q() == 0 &&
           input.text_runs().value == 0;
}

// True when the paint data of `node` is not a Text payload, the only paint data the layout input
// reads.
bool paint_is_not_text(const ui::Node& node) {
    const auto& paint = node.paint_data();
    return !paint || paint->kind != ui::PaintKind::Text;
}

// A leaf whose only input dirt is Paint, and whose input carries no text: nothing that paint can
// have changed reaches the layout input of a node that is not a text payload, so the retained input
// is still exact. The dirt is typically the layout's own write: `apply_layout` sets the bounds of a
// row that only moved, which marks it Paint and Render, and the next round of the frame would
// rebuild every such node for nothing.
bool paint_only_leaf(const ui::Node& node, const ui::layout::LayoutInput& input) {
    return !ui::has_any(node.dirty(), ui::Dirty::Style | ui::Dirty::Layout) &&
           node.live_children().empty() && input.children.empty() && paint_is_not_text(node) &&
           input_has_no_text(input);
}

} // namespace

// A retained input that this pass may keep as it is: it was built for this node, nothing under the
// node is dirty, and no restyle root is on or above it.
bool keep_input(const ui::Node& node, const ui::layout::LayoutInput& input,
                const LayoutInputReuse& reuse, bool on_path) {
    if (reuse.force_all || input.subtree_signature == 0 || input.id != node.id()) {
        return false;
    }
    if (ui::has_any(node.subtree_dirty(), kInputDirt) && !paint_only_leaf(node, input)) {
        return false;
    }
    return !on_path || (!reuse.roots.contains(&node) && !reuse.path.contains(&node));
}

// A node that was only moved: it carries Layout and Paint dirt (a keyed list detaches a row and
// inserts it again, which marks the row exactly that), but nothing that reaches its own layout
// input changed, and every child's retained input can be kept. A reordered list of N rows then
// rebuilds nothing below its parent instead of N inputs, each with a style copy and a hash.
//
// What the node's own input is made of, and why each part is unchanged here:
//   * the computed style: a style change marks Style, or puts the node under a restyle root (the
//     caller's `on_path`/roots test), neither of which is the case;
//   * the text, wrap flag, size runs and list marker: all read from a Text payload, which this node
//     and its retained input do not have;
//   * the table spans: compared below, a node with ARIA attributes is rebuilt;
//   * a parked node's shaped style: a parked node rebuilds. A SafeArea node's padding comes from
//   the
//     window metrics, and any change of those rebuilds the whole input (`reuse.force_all`);
//   * the child list: a changed one marks Children, which declines.
bool moved_node_keepable(const ui::Node& node, const ui::layout::LayoutInput& input,
                         const LayoutInputReuse& reuse, bool on_path) {
    if (reuse.force_all || input.subtree_signature == 0 || input.id != node.id() ||
        (on_path && (reuse.roots.contains(&node) || reuse.path.contains(&node)))) {
        return false;
    }
    if (ui::has_any(node.dirty(), ui::Dirty::Style | ui::Dirty::Children) || node.parked() ||
        (reuse.motion != nullptr && reuse.motion->shapes(node.id())) || !paint_is_not_text(node) ||
        !input_has_no_text(input) || !node.aria_attributes().empty() || input.col_span() != 1 ||
        input.row_span() != 1 || node.live_children().size() != input.children.size()) {
        return false;
    }
    std::size_t index = 0;
    for (const auto& child : node.live_children()) {
        if (!keep_input(*child, input.children[index++], reuse, false)) {
            return false;
        }
    }
    return true;
}

} // namespace tessera::app
