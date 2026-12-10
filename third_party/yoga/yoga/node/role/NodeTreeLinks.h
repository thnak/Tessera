/*
 * Tessera local patch (sixteenth): NodeTreeLinks.
 *
 * One role of a yoga::Node: where the node sits in the tree: its owner and its child list. See third_party/yoga/PATCHES.md (patch 16) and
 * docs/design/node-cache-line-groups.md for the role table and who reads and writes it.
 */

#pragma once

#include <vector>

namespace facebook::yoga {

class Node;

// Written by insert/remove/replace/clone and read by every walk; the owner is what a dirty mark
// climbs. 32 bytes.
struct NodeTreeLinks {
  Node* owner = nullptr;
  std::vector<Node*> children;
};

static_assert(sizeof(NodeTreeLinks) <= 64, "a node role must fit one cache line");

} // namespace facebook::yoga
