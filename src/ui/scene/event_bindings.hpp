// SPDX-License-Identifier: MIT
//
// Internal: the one place generated event bindings run for a dispatch that is not
// `dispatch_event_to` (the hover boundary events), so the node-space mapping of the pointer
// position has one owner.
#pragma once

#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/node.hpp"

namespace tessera::ui {

// Runs `node`'s generated bindings for `event` on a read-only copy whose pointer position is mapped
// into the node's box space (jsx-intrinsics-v1 common-and-events section 2). Free for a node
// without bindings.
// `capture` selects the capture-phase bindings (issue #1861); default runs Target/bubble ones.
void run_bindings_in_node_space(const Node& node, const Event& event, bool capture = false);

} // namespace tessera::ui
