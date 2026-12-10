/*
 * Tessera local patch (sixteenth): NodeStyleBox.
 *
 * One role of a yoga::Node: the box edges of the style: margin, padding and border. See third_party/yoga/PATCHES.md (patch 16) and
 * docs/design/node-cache-line-groups.md for the role table and who reads and writes it.
 */

#pragma once

#include <array>

#include <yoga/enums/Edge.h>
#include <yoga/style/StyleValueHandle.h>

namespace facebook::yoga {

using StyleEdges = std::array<StyleValueHandle, ordinalCount<Edge>()>;

// Nine handles each. 54 bytes.
struct NodeStyleBox {
  StyleEdges margin{};
  StyleEdges padding{};
  StyleEdges border{};
};

static_assert(sizeof(NodeStyleBox) <= 64, "a node role must fit one cache line");

} // namespace facebook::yoga
