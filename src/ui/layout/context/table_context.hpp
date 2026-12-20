// SPDX-License-Identifier: MIT
//
// The table context's dispatch-table entry (ADR-143 slice 6). Kept in its own light header so
// `ContextEngine::reset_tree` registers it without pulling the table implementation in.

#pragma once

#include "context/dispatcher.hpp"

namespace tessera::ui::layout::ctx {

// Lays out a `display: table` (or `inline-table`) container: structure, column and row sizing,
// captions, and cell positioning through the dispatcher. Registered for `ContextKind::Table`.
[[nodiscard]] ContextOutput compute_table(LayoutTree& tree, LayoutNode& node,
                                          const ContextInput& input);

} // namespace tessera::ui::layout::ctx
