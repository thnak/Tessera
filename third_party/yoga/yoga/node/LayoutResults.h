/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <array>
#include <memory>

#include <yoga/debug/AssertFatal.h>
#include <yoga/enums/Dimension.h>
#include <yoga/enums/Direction.h>
#include <yoga/enums/Edge.h>
#include <yoga/enums/PhysicalEdge.h>
#include <yoga/node/CachedMeasurement.h>
#include <yoga/node/role/NodeFlexState.h>
#include <yoga/node/role/NodeLayoutBox.h>
#include <yoga/node/role/NodeLayoutResult.h>
#include <yoga/node/role/NodeMeasureCache.h>
#include <yoga/node/role/NodeMeasureOverflow.h>
#include <yoga/node/role/NodeMeasureStamp.h>
#include <yoga/numeric/FloatOptional.h>

namespace facebook::yoga {

// Tessera patch (sixteenth): LayoutResults is the facade over the layout roles of a node (result,
// box, flex state, measurement cache, stamp, overflow block). It keeps the value semantics it always
// had (copy, assign, `= {}`) and gives the layout code named accessors instead of fields; which
// role a datum lives in is decided here and in the role headers, not at the call site.
struct LayoutResults {
  // This value was chosen based on empirical data:
  // 98% of analyzed layouts require less than 8 entries.
  //
  // Tessera patch: upstream is 8. A container with thousands of children that a dirty ancestor
  // re-measures under about ten different constraints per frame (flex-basis, grow and stretch
  // passes) cycles an 8-slot cache forever, so every pass misses and walks every child again; at
  // 12k nodes that was ~11.7k cache hits and ~3.6 ms per frame. 16 slots hold the whole set.
  static constexpr int32_t MaxCachedMeasurements = NodeMeasureOverflow::MaxCachedMeasurements;
  // Tessera patch: only the first InlineCachedMeasurements entries live in the node (patch 4).
  static constexpr int32_t InlineCachedMeasurements = NodeMeasureCache::InlineCachedMeasurements;

  // Flex state (the parent's flex-basis step).
  FloatOptional computedFlexBasis() const {
    return flex_.computedFlexBasis;
  }
  void setComputedFlexBasis(FloatOptional value) {
    flex_.computedFlexBasis = value;
  }
  uint32_t computedFlexBasisGeneration() const {
    return flex_.computedFlexBasisGeneration;
  }
  void setComputedFlexBasisGeneration(uint32_t value) {
    flex_.computedFlexBasisGeneration = value;
  }

  // Cache stamp.
  uint32_t generationCount() const {
    return result_.generationCount();
  }
  void setGenerationCount(uint32_t value) {
    result_.setGenerationCount(value);
  }
  uint32_t configVersion() const {
    return stamp_.configVersion;
  }
  void setConfigVersion(uint32_t value) {
    stamp_.configVersion = value;
  }
  Direction lastOwnerDirection() const {
    return stamp_.lastOwnerDirection;
  }
  void setLastOwnerDirection(Direction value) {
    stamp_.lastOwnerDirection = value;
  }
  uint8_t nextCachedMeasurementsIndex() const {
    return stamp_.nextCachedMeasurementsIndex;
  }
  void setNextCachedMeasurementsIndex(uint32_t value) {
    stamp_.nextCachedMeasurementsIndex = static_cast<uint8_t>(value);
  }

  // Slot `index` (< MaxCachedMeasurements). The writer grows the lazy block on first use of a slot
  // past the inline ones; the reader only ever asks for a slot that was written since the last
  // reset, and answers a default entry for any other.
  CachedMeasurement& cachedMeasurementForWrite(uint32_t index) {
    if (index < static_cast<uint32_t>(InlineCachedMeasurements)) {
      return cache_.inlineMeasurements[index];
    }
    if (overflow_.block == nullptr) {
      overflow_.block = std::make_unique<NodeMeasureOverflow::Block>();
    }
    return (*overflow_.block)[index - InlineCachedMeasurements];
  }

  const CachedMeasurement& cachedMeasurement(uint32_t index) const {
    static const CachedMeasurement kEmpty{};
    if (index < static_cast<uint32_t>(InlineCachedMeasurements)) {
      return cache_.inlineMeasurements[index];
    }
    return overflow_.block != nullptr ? (*overflow_.block)[index - InlineCachedMeasurements]
                                      : kEmpty;
  }

  CachedMeasurement& cachedLayout() {
    return cache_.cachedLayout;
  }
  const CachedMeasurement& cachedLayout() const {
    return cache_.cachedLayout;
  }

  // Box.
  Direction direction() const {
    return box_.direction();
  }
  void setDirection(Direction direction) {
    box_.setDirection(direction);
  }
  bool hadOverflow() const {
    return box_.hadOverflow();
  }
  void setHadOverflow(bool hadOverflow) {
    box_.setHadOverflow(hadOverflow);
  }
  float measuredDimension(Dimension axis) const {
    return box_.measuredDimension(axis);
  }
  void setMeasuredDimension(Dimension axis, float dimension) {
    box_.setMeasuredDimension(axis, dimension);
  }
  float margin(PhysicalEdge physicalEdge) const {
    return box_.margin(physicalEdge);
  }
  void setMargin(PhysicalEdge physicalEdge, float dimension) {
    box_.setMargin(physicalEdge, dimension);
  }
  float border(PhysicalEdge physicalEdge) const {
    return box_.border(physicalEdge);
  }
  void setBorder(PhysicalEdge physicalEdge, float dimension) {
    box_.setBorder(physicalEdge, dimension);
  }
  float padding(PhysicalEdge physicalEdge) const {
    return box_.padding(physicalEdge);
  }
  void setPadding(PhysicalEdge physicalEdge, float dimension) {
    box_.setPadding(physicalEdge, dimension);
  }

  // Result.
  float dimension(Dimension axis) const {
    return result_.dimension(axis);
  }
  void setDimension(Dimension axis, float dimension) {
    result_.setDimension(axis, dimension);
  }
  float position(PhysicalEdge physicalEdge) const {
    return result_.position(physicalEdge);
  }
  void setPosition(PhysicalEdge physicalEdge, float dimension) {
    result_.setPosition(physicalEdge, dimension);
  }

  // Flex line index (the parent's line building).
  uint32_t lineIndex() const {
    return flex_.lineIndex;
  }
  void setLineIndex(uint32_t value) {
    flex_.lineIndex = value;
  }

 private:
  NodeLayoutResult result_;
  NodeLayoutBox box_;
  NodeFlexState flex_;
  NodeMeasureCache cache_;
  NodeMeasureStamp stamp_;
  NodeMeasureOverflow overflow_;
};

} // namespace facebook::yoga
