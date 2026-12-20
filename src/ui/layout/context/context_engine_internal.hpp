// SPDX-License-Identifier: MIT
//
// Internal seam between the formatting-context engine's public entry points and its retained
// `LayoutInput` -> `LayoutTree` sync (ADR-143 slice 3).

#pragma once

#include "context/layout_tree.hpp"
#include "tessera/ui/layout/layout_engine.hpp"

#include <cstdint>

namespace tessera::ui::layout::ctx {

struct SyncScope {
    LayoutTree& tree;
    const LayoutInput& root_input;
    const LayoutViewport& viewport;
    std::uint32_t pass = 0;
    bool failed = false;
};

// Syncs the input tree into the store, reusing nodes by id, applying changed styles/text and
// reconciling child lists. Sets `scope.failed` on a duplicate id or a node arriving from another
// parent; the caller then resets the store and syncs once from scratch.
[[nodiscard]] LayoutNode* sync_input(SyncScope& scope);

} // namespace tessera::ui::layout::ctx
