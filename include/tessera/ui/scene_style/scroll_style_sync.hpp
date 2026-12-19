// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/node_fwd.hpp"

#include <cstddef>

namespace tessera::ui::style {

class CompiledStyleSheet;
class SceneStyleTree;

struct ScrollStyleSyncResult {
    std::size_t nodes = 0;   // nodes whose style was resolved
    std::size_t changed = 0; // nodes whose scroll runtime input changed
};

// Walks `root` and applies the scroll runtime inputs of every node's computed style
// (`style_apply::apply_scroll_style`), resolving it through the same captured `SceneStyleTree` the
// paint sync uses. Call it between style resolution and the frame's layout/paint work; a steady
// scene stays clean because the setters are no-ops when the value is unchanged. No allocation
// beyond the styles the tree already caches.
[[nodiscard]] ScrollStyleSyncResult sync_scroll_style(Node& root, SceneStyleTree& tree,
                                                      const CompiledStyleSheet& sheet);

} // namespace tessera::ui::style
