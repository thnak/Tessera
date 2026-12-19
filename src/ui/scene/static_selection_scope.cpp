// SPDX-License-Identifier: MIT
//
// The scope snapshot collector (issue #1326 slice 3a). See static_selection_scope.hpp for the
// contract; the notes here are the *why* behind the three choices a reader is most likely to
// second-guess.
//
// Block boundaries without a stored display: nodes carry no computed display of their own - it
// lives in the style the host resolved for them. The walk carries the nearest block-level ancestor
// down as it descends, resolving each candidate's own display on the way (one style lookup per
// candidate; the ancestors on the path were already resolved when their own candidacy or their
// descendant's block ancestor was computed this same walk - the walk never resolves a node's
// style twice). A candidate starts a new block when its block ancestor is a different node than
// the previous candidate's. The first candidate always starts one: copied text begins a paragraph
// there by definition. Keywords are compared lower-cased and trimmed to match the layout engine's
// own reading (`computed_property` + lower/trim in layout_style.cpp); `none`/`contents` never
// form a block ancestor (a `display: contents` wrapper is transparent to its children in CSS, and
// a `display: none` subtree renders nothing a copy may read - though candidacy already excludes
// unrendered nodes only via the walk's own `rendered()` gate below).
//
// Live children, not children(): parked subtrees are dormant - the passes skip them, their text is
// not on screen, and a selection scope must not name what the user cannot see. A candidate whose
// text is hidden (`rendered()` false, e.g. under a `display: none` ancestor) is likewise skipped:
// slice 2's revalidate treats it as dead, and the snapshot should start from the same premise.
//
// Duplicate ids refuse the whole snapshot rather than silently keeping the first: generated code
// promises unique ids per tree, and a collision means the scope root is not the scene the caller
// thinks it is. Failing soft to empty keeps single-node selection (which never reads the
// snapshot) working and leaves the cross-node slices an honest "no scope".

#include "node_lookup.hpp"
#include "static_selection_scope.hpp"
#include "tessera/foundation/value/property_id.hpp"
#include "tessera/foundation/value/style_value.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <algorithm>
#include <cctype>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::ui {
namespace {

// The candidate predicate, mirrored from the bridge (static_selection.cpp's is_candidate) without
// naming its internals: Text kind, painted non-empty text, no spans, user-select allows. Written
// out here rather than shared because the two TUs compile into the same library but the bridge's
// predicate is file-local; duplicating four checks is cheaper than growing the router-visible
// header. If slice 3b+ needs the two to agree mechanically, hoist this into the scope header.
bool scope_candidate(const Node& node) {
    if (node.element_kind() != ElementKind::Text) {
        return false;
    }
    const std::optional<PaintData>& data = node.paint_data();
    if (!data.has_value() || data->kind != PaintKind::Text || data->text.empty()) {
        return false;
    }
    if (!data->spans().empty()) {
        return false;
    }
    return node.text_selection_allowed();
}

// The node's painted text length - the only text fact the snapshot keeps. Zero when the node
// carries no text payload (validate then clamps every offset to 0, which is the honest answer).
std::uint32_t text_bytes_of(const Node& node) {
    const std::optional<PaintData>& data = node.paint_data();
    if (!data.has_value() || data->kind != PaintKind::Text) {
        return 0;
    }
    return static_cast<std::uint32_t>(data->text.size());
}

// `display` keyword is block-forming for copied-text purposes: anything that lays its contents
// out as block boxes (block, flex, grid, table and table-cell/caption, list-item). The initial
// value `inline` does not, neither do the transparent/hidden keywords, and table-internal roles
// (row, row-group, column, column-group, header/footer-group) do not start a paragraph - their
// cells' text flows into the table's block. Compared lower-cased, matching layout's own read.
bool is_block_display(std::string_view keyword) noexcept {
    return keyword == "block" || keyword == "flex" || keyword == "grid" || keyword == "table" ||
           keyword == "table-cell" || keyword == "table-caption" || keyword == "list-item" ||
           keyword == "flow-root";
}

bool is_block_level(paint::StyleProvider* styles, const Node& node) {
    if (styles == nullptr) {
        return false; // no provider: every display is the initial `inline`
    }
    const style::StyleValue display =
        styles->resolve(node).keyword_or_raw(style::PropertyId::Display);
    if (!display) {
        return false;
    }
    std::string lowered;
    lowered.reserve(display->size());
    for (const char ch : *display) {
        lowered.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    // Trimmed like layout's read; the entries below are single keywords.
    const std::size_t first = lowered.find_first_not_of(" \t\r\n\f\v");
    if (first == std::string::npos) {
        return false;
    }
    const std::size_t last = lowered.find_last_not_of(" \t\r\n\f\v");
    return is_block_display(std::string_view(lowered).substr(first, last - first + 1));
}

struct Walk {
    ScopeSnapshot& out;
    paint::StyleProvider* styles;
    bool refused = false;
    // The block ancestor of the previous emitted entry; null before the first.
    const Node* previous_block = nullptr;
    bool have_previous = false;
};

// Preorder over live children. `block_ancestor` is the nearest block-level ancestor of `node`
// (itself included when it is block-level); null when none has been seen on this path.
void walk(Walk& state, const Node& node, const Node* block_ancestor, std::size_t depth) {
    if (state.refused) {
        return;
    }
    if (depth > kScopeMaxDepth) {
        state.refused = true;
        return;
    }
    // A block-level node is its own block ancestor for itself and its subtree.
    const Node* own_block = block_ancestor;
    if (is_block_level(state.styles, node)) {
        own_block = &node;
    }
    if (node.rendered() && scope_candidate(node)) {
        if (state.out.entries.size() >= kScopeMaxEntries) {
            state.refused = true;
            return;
        }
        // Duplicate ids would break the side table's strict-key invariant; refuse rather than
        // keep whichever came first in document order.
        for (const ScopeEntry& seen : state.out.entries) {
            if (seen.id == node.id()) {
                state.refused = true;
                return;
            }
        }
        ScopeEntry entry;
        entry.id = node.id();
        entry.serial = node.serial();
        entry.text_bytes = text_bytes_of(node);
        entry.selectable = true; // the candidate predicate already required user-select allows
        entry.block_before = !state.have_previous || own_block != state.previous_block;
        state.out.entries.push_back(entry);
        state.previous_block = own_block;
        state.have_previous = true;
    }
    for (const auto& child : node.live_children()) {
        walk(state, *child, own_block, depth + 1);
        if (state.refused) {
            return;
        }
    }
}

} // namespace

std::optional<std::uint32_t> ScopeSnapshot::index_of(NodeId id) const {
    // A heterogenous lower_bound: the search value is a bare NodeId, the range holds
    // (id, index) pairs. The comparator must take the pair first (element < value); the
    // standard's partition predicate then stays consistent over the sorted table. (Slice
    // 3c's cross-node drag was the first caller to look up a hit node's id mid-gesture;
    // the press path's own lookup had been passing by luck of layout order.)
    const auto it = std::lower_bound(by_id.begin(), by_id.end(), id,
                                     [](const std::pair<NodeId, std::uint32_t>& entry,
                                        NodeId value) { return entry.first < value; });
    if (it == by_id.end() || it->first != id) {
        return std::nullopt;
    }
    return it->second;
}

bool collect_scope_snapshot(ScopeSnapshot& out, const Node& root, paint::StyleProvider* styles) {
    out.clear();
    Walk state{out, styles, false, nullptr, false};
    walk(state, root, nullptr, 0);
    if (state.refused) {
        out.clear();
        return false;
    }
    out.by_id.reserve(out.entries.size());
    for (std::uint32_t index = 0; index < out.entries.size(); ++index) {
        out.by_id.emplace_back(out.entries[index].id, index);
    }
    std::sort(out.by_id.begin(), out.by_id.end(),
              [](const auto& lhs, const auto& rhs) { return lhs.first < rhs.first; });
    return true;
}

ScopeValidation validate_scope_offset(const ScopeSnapshot& snapshot, const Node& root,
                                      std::uint32_t entry_index, std::size_t offset) {
    ScopeValidation result;
    if (entry_index >= snapshot.entries.size()) {
        return result;
    }
    const ScopeEntry& entry = snapshot.entries[entry_index];
    // find_node_in walks children() (parked included): a parked node is still the same node, and
    // the serial check below is what distinguishes it from a rebuilt stranger. The caller decides
    // whether "alive but parked" is selectable; this helper only answers identity and fit.
    const Node* found = find_node_in(const_cast<Node&>(root), entry.id);
    if (found == nullptr || found->serial() != entry.serial) {
        return result; // dead: gone, or a rebuilt node wearing the id
    }
    result.alive = true;
    result.clamped_offset = std::min(offset, static_cast<std::size_t>(text_bytes_of(*found)));
    return result;
}

} // namespace tessera::ui
