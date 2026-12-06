// SPDX-License-Identifier: MIT
//
// A record of which nodes got `Dirty::Style` after a point in the frame.
//
// `Dirty::Style` stays set until `end_frame`, so a second restyle round of the same frame (a
// virtual list or `content-visibility` changed what the scene holds) cannot tell the nodes the
// first round already restyled from the ones marked since, and restyles the whole dirty part again.
// While a log is installed, `Node::mark_dirty` appends each node it marks `Dirty::Style` (also when
// the bit was already set), so the next round can restyle just those.
//
// The log is per thread, like the scene. The pointers are only compared until the style tree has
// confirmed the node is still in the scene, since a node may be destroyed after it was marked.

#pragma once

#include <vector>

namespace tessera::ui {

class Node;

// Installs `log` (null removes it); returns the log that was installed before.
std::vector<const Node*>* set_style_mark_log(std::vector<const Node*>* log) noexcept;

// Forgets which children were detached from which parent. A style pass calls it: a child that
// returns to its old parent before the next pass keeps its style (`Node::insert_child` leaves out
// Dirty::Style for it), and after a pass the ancestors it left may have been restyled without it.
void forget_detached_children() noexcept;

} // namespace tessera::ui
