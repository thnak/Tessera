// SPDX-License-Identifier: MIT
//
// The leaf context (ADR-143 slice 4): text and measured elements, through `TextMeasureCache`.
// Reproduces the old engine's `measureNodeWithMeasureFunc` arithmetic so a text leaf keeps the
// exact box the old engine produced (docs/design/layout-contexts.md).

#pragma once

#include "context/layout_tree.hpp"

namespace tessera::ui::layout::ctx {

enum class LeafSizingMode : std::uint8_t { StretchFit, MaxContent, FitContent };

[[nodiscard]] ContextOutput compute_leaf(LayoutTree& tree, LayoutNode& node,
                                         const ContextInput& input);

} // namespace tessera::ui::layout::ctx
