// SPDX-License-Identifier: MIT
//
// The grid lanes context's dispatch-table entry (ADR-143 slice 9). Kept in its own light header so
// `ContextEngine::reset_tree` registers it without pulling the implementation in.

#pragma once

#include "context/dispatcher.hpp"

namespace tessera::ui::layout::ctx {

// Lays out a `display: grid-lanes` container: the columns template is the lane axis, items are
// measured once at their lane width and placed in the shortest lane. Registered for
// `ContextKind::GridLanes`.
[[nodiscard]] ContextOutput compute_grid_lanes(LayoutTree& tree, LayoutNode& node,
                                               const ContextInput& input);

} // namespace tessera::ui::layout::ctx
