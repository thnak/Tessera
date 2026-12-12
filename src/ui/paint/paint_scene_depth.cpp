// SPDX-License-Identifier: MIT
//
// The paint walk's depth refusal (docs/design/scene-graph.md section 5): the recursive paint
// walk is bounded by the scene insertion invariant (`kMaxSceneDepth`), so a root whose cached
// height is already at the cap - a saturated value no legal scene can produce - is refused here,
// at the one public entry, rather than recursed into. Split out of paint_pass.cpp so that file
// stays under the size gate.

#include "paint_scene_depth.hpp"
#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/scene/node.hpp"

#include <stdexcept>

namespace tessera::ui::paint {

void check_scene_depth(const Node& root) {
    // One read of the cached height: the refusal `add_child` makes, rechecked at the entry the
    // recursive walk is launched from, so the frame pays nothing per node.
    if (root.subtree_height() >= Node::kMaxDepth) {
        throw std::invalid_argument("scene root exceeds the maximum scene depth (kMaxSceneDepth)");
    }
}

} // namespace tessera::ui::paint
