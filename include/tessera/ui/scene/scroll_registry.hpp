// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/node_fwd.hpp"

#include <cstddef>
#include <vector>

// The scroll containers of this thread's scenes, so the frame's scroll stepping visits the few
// nodes that can hold a smooth move, a fling or a scrollbar fade instead of walking every node of
// the scene (a 3,000-row table is 48,000 nodes, and the three stepping walks ran on every frame a
// pointer move had shown a thumb). A node joins when it becomes scrollable or gains scroll activity
// and leaves when it dies; `collect_under` drops the ones that are neither scrollable nor active.
//
// Thread-local on purpose, like the detached-row table in node.cpp: a scene is built, stepped and
// destroyed on one thread, which is also what makes the raw pointers safe.
namespace tessera::ui::scroll_registry {

// Idempotent; called by the Node scroll setters, never by feature code.
void note(Node& node);

// Called by the Node destructor. One thread-local emptiness test when nothing is registered.
void forget(const Node* node) noexcept;

// Replaces `out` with the registered nodes that sit under `root` (root included), pruning the
// inert ones. A snapshot, because stepping a node can register others.
void collect_under(const Node& root, std::vector<Node*>& out);

// How many nodes this thread has registered (tests).
[[nodiscard]] std::size_t size() noexcept;

} // namespace tessera::ui::scroll_registry
