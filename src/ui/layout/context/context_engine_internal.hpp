// SPDX-License-Identifier: MIT
//
// Internal seam between the formatting-context engine's public entry points and its retained
// `LayoutInput` -> `LayoutTree` sync (ADR-143 slice 3).

#pragma once

#include "context/layout_tree.hpp"
#include "context/style_resolve.hpp"
#include "tessera/ui/layout/layout_engine.hpp"

#include <cstdint>
#include <unordered_map>

namespace tessera::ui::layout::ctx {

struct SyncScope {
    LayoutTree& tree;
    const LayoutInput& root_input;
    const LayoutViewport& viewport;
    std::uint32_t pass = 0;
    bool failed = false;
    // The viewport did not move and this is not the first pass, so a nonzero input
    // `subtree_signature` equal to the node's stored one may skip the whole subtree.
    bool may_skip = false;
    // `resolve_style` is a pure function of the layout digest `style_digest_for` builds (it covers
    // every declaration the resolved projection reads, the container context, the parent fill, the
    // forwarded contents values and the viewport), so a pass that resolves many nodes sharing one
    // computed style resolves the first and copies the rest - the cold frame's dominant cost.
    std::unordered_map<std::uint64_t, HeldStyle>* style_memo = nullptr;
    // Shared scratch for the child lists being reconciled: each level appends its children above
    // the entries of its ancestors and pops them after the reconcile. Null: a local list per node.
    std::vector<LayoutNode*>* children_scratch = nullptr;
};

// Syncs the input tree into the store, reusing nodes by id, applying changed styles/text and
// reconciling child lists. Sets `scope.failed` on a duplicate id or a node arriving from another
// parent; the caller then resets the store and syncs once from scratch.
[[nodiscard]] LayoutNode* sync_input(SyncScope& scope);

} // namespace tessera::ui::layout::ctx
