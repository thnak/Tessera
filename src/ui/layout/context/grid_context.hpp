// SPDX-License-Identifier: MIT
//
// The grid context's dispatch-table entry (ADR-143 slice 5). Kept in its own light header so
// `ContextEngine::reset_tree` registers it without pulling the grid implementation in.

#pragma once

#include "context/dispatcher.hpp"

namespace tessera::ui::layout::ctx {

// Lays out a `display: grid` (or `inline-grid`) container: track sizing, placement and item
// positioning through the dispatcher. Registered for `ContextKind::Grid`.
[[nodiscard]] ContextOutput compute_grid(LayoutTree& tree, LayoutNode& node,
                                         const ContextInput& input);

// The size-stable keep rule (ADR-143 sections 3.4 and 6.1): a grid whose tracks depend only on the
// container (fixed, percentage or `fr`, with no content-sized or implicit-auto track) can keep its
// cached layout when a dirty child's recomputed size is unchanged.
[[nodiscard]] bool can_keep_grid_children(const LayoutNode& node) noexcept;

} // namespace tessera::ui::layout::ctx
