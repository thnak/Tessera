/*
 * Tessera local patch (sixteenth): NodeLayoutBox.
 *
 * One role of a yoga::Node: the resolved margin, border and padding, the measured size, the resolved direction and the overflow flag. See third_party/yoga/PATCHES.md (patch 16) and
 * docs/design/node-cache-line-groups.md for the role table and who reads and writes it.
 */

#pragma once

#include <array>

#include <yoga/enums/Dimension.h>
#include <yoga/enums/Direction.h>
#include <yoga/enums/PhysicalEdge.h>
#include <yoga/numeric/FloatOptional.h>

namespace facebook::yoga {

// Written by the node's own layout, read by the embedder (YGNodeLayoutGetMargin...) and by the
// parent for measured sizes. 57 bytes.
class NodeLayoutBox {
 public:
  float measuredDimension(Dimension axis) const {
    return measuredDimensions_[yoga::to_underlying(axis)];
  }
  void setMeasuredDimension(Dimension axis, float value) {
    measuredDimensions_[yoga::to_underlying(axis)] = value;
  }
  float margin(PhysicalEdge edge) const {
    return margin_[yoga::to_underlying(edge)];
  }
  void setMargin(PhysicalEdge edge, float value) {
    margin_[yoga::to_underlying(edge)] = value;
  }
  float border(PhysicalEdge edge) const {
    return border_[yoga::to_underlying(edge)];
  }
  void setBorder(PhysicalEdge edge, float value) {
    border_[yoga::to_underlying(edge)] = value;
  }
  float padding(PhysicalEdge edge) const {
    return padding_[yoga::to_underlying(edge)];
  }
  void setPadding(PhysicalEdge edge, float value) {
    padding_[yoga::to_underlying(edge)] = value;
  }
  Direction direction() const {
    return direction_;
  }
  void setDirection(Direction value) {
    direction_ = value;
  }
  bool hadOverflow() const {
    return hadOverflow_;
  }
  void setHadOverflow(bool value) {
    hadOverflow_ = value;
  }

 private:
  std::array<float, 2> measuredDimensions_ = {{YGUndefined, YGUndefined}};
  std::array<float, 4> margin_ = {};
  std::array<float, 4> border_ = {};
  std::array<float, 4> padding_ = {};
  Direction direction_ : bitCount<Direction>() = Direction::Inherit;
  bool hadOverflow_ : 1 = false;
};

static_assert(sizeof(NodeLayoutBox) <= 64, "a node role must fit one cache line");

} // namespace facebook::yoga
