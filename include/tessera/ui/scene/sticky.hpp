// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/node_fwd.hpp"

// Horizontal `position: sticky` (docs/specs/scroll-and-gestures-v1.md section 6): the walk that
// re-resolves the sticky boxes under a node after its layout or scroll offset changed.
namespace tessera::ui {

// False until any node was made sticky, so a scene without sticky boxes never walks for them.
[[nodiscard]] bool has_sticky_nodes() noexcept;

// Resolves every sticky node in the subtree of `root`, `root` included.
void resolve_sticky_subtree(Node& root);

} // namespace tessera::ui
