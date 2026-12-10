/*
 * Tessera local patch (sixteenth): NodeContext.
 *
 * One role of a yoga::Node: the embedder-facing identity of a node: context pointer, config, node type, display:contents child count. See third_party/yoga/PATCHES.md (patch 16) and
 * docs/design/node-cache-line-groups.md for the role table and who reads and writes it.
 */

#pragma once

#include <cstdint>

#include <yoga/config/Config.h>
#include <yoga/enums/NodeType.h>

namespace facebook::yoga {

// Written when the node is created or configured; read for the config (errata, point scale,
// version) and for the contents count on the parent. 24 bytes.
struct NodeContext {
  void* context = nullptr;
  const Config* config = nullptr;
  uint32_t contentsChildrenCount = 0;
  NodeType nodeType : bitCount<NodeType>() = NodeType::Default;
};

static_assert(sizeof(NodeContext) <= 64, "a node role must fit one cache line");

} // namespace facebook::yoga
