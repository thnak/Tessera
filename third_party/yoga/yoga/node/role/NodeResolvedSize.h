/*
 * Tessera local patch (sixteenth): NodeResolvedSize.
 *
 * One role of a yoga::Node: the style dimensions after min==max folding (processDimensions). See third_party/yoga/PATCHES.md (patch 16) and
 * docs/design/node-cache-line-groups.md for the role table and who reads and writes it.
 */

#pragma once

#include <array>

#include <yoga/style/StyleLength.h>

namespace facebook::yoga {

// Derived from the style by processDimensions(); read for every child that resolves a size. 16 bytes.
struct NodeResolvedSize {
  std::array<StyleLength, 2> dimensions{{StyleLength::undefined(), StyleLength::undefined()}};
};

static_assert(sizeof(NodeResolvedSize) <= 64, "a node role must fit one cache line");

} // namespace facebook::yoga
