/*
 * Tessera local patch (sixteenth): NodeFlexState.
 *
 * One role of a yoga::Node: the per-pass flex scratch of a node: computed flex basis, its generation and the flex line index. See third_party/yoga/PATCHES.md (patch 16) and
 * docs/design/node-cache-line-groups.md for the role table and who reads and writes it.
 */

#pragma once

#include <cstdint>

#include <yoga/numeric/FloatOptional.h>

namespace facebook::yoga {

// Written by the flex-basis step of the parent's pass, read by line building and flexing. 12 bytes.
struct NodeFlexState {
  FloatOptional computedFlexBasis = {};
  uint32_t computedFlexBasisGeneration = 0;
  uint32_t lineIndex = 0;
};

static_assert(sizeof(NodeFlexState) <= 64, "a node role must fit one cache line");

} // namespace facebook::yoga
