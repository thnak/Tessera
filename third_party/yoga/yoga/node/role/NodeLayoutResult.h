/*
 * Tessera local patch (sixteenth): NodeLayoutResult.
 *
 * One role of a yoga::Node: the computed position and dimensions of the node and the generation that produced them. See third_party/yoga/PATCHES.md (patch 16) and
 * docs/design/node-cache-line-groups.md for the role table and who reads and writes it.
 */

#pragma once

#include <array>
#include <cstdint>

#include <yoga/enums/Dimension.h>
#include <yoga/enums/PhysicalEdge.h>
#include <yoga/numeric/FloatOptional.h>

namespace facebook::yoga {

// What the embedder reads back (YGNodeLayoutGetLeft/Width...) and what the flex loop writes for every
// child. 28 bytes.
class NodeLayoutResult {
 public:
  float dimension(Dimension axis) const {
    return dimensions_[yoga::to_underlying(axis)];
  }
  void setDimension(Dimension axis, float value) {
    dimensions_[yoga::to_underlying(axis)] = value;
  }
  float position(PhysicalEdge edge) const {
    return position_[yoga::to_underlying(edge)];
  }
  void setPosition(PhysicalEdge edge, float value) {
    position_[yoga::to_underlying(edge)] = value;
  }
  uint32_t generationCount() const {
    return generationCount_;
  }
  void setGenerationCount(uint32_t value) {
    generationCount_ = value;
  }

 private:
  std::array<float, 2> dimensions_ = {{YGUndefined, YGUndefined}};
  std::array<float, 4> position_ = {};
  uint32_t generationCount_ = 0;
};

static_assert(sizeof(NodeLayoutResult) <= 64, "a node role must fit one cache line");

} // namespace facebook::yoga
