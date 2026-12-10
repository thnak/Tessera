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
#include <yoga/node/NodeGroups.h>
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
  // The layout results of the node whose group 0 is at `hot` (a view; the roles are in its groups).
  explicit LayoutResults(void* hot) : hot_(hot) {}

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
    return flexState().computedFlexBasis;
  }
  void setComputedFlexBasis(FloatOptional value) {
    flexState().computedFlexBasis = value;
  }
  uint32_t computedFlexBasisGeneration() const {
    return flexState().computedFlexBasisGeneration;
  }
  void setComputedFlexBasisGeneration(uint32_t value) {
    flexState().computedFlexBasisGeneration = value;
  }

  // Cache stamp.
  uint32_t generationCount() const {
    return result().generationCount();
  }
  void setGenerationCount(uint32_t value) {
    result().setGenerationCount(value);
  }
  uint32_t configVersion() const {
    return stamp().configVersion;
  }
  void setConfigVersion(uint32_t value) {
    stamp().configVersion = value;
  }
  Direction lastOwnerDirection() const {
    return stamp().lastOwnerDirection;
  }
  void setLastOwnerDirection(Direction value) {
    stamp().lastOwnerDirection = value;
  }
  uint8_t nextCachedMeasurementsIndex() const {
    return stamp().nextCachedMeasurementsIndex;
  }
  void setNextCachedMeasurementsIndex(uint32_t value) {
    stamp().nextCachedMeasurementsIndex = static_cast<uint8_t>(value);
  }

  // Slot `index` (< MaxCachedMeasurements). The writer grows the lazy block on first use of a slot
  // past the inline ones; the reader only ever asks for a slot that was written since the last
  // reset, and answers a default entry for any other.
  CachedMeasurement& cachedMeasurementForWrite(uint32_t index) {
    if (index < static_cast<uint32_t>(InlineCachedMeasurements)) {
      return cache().inlineMeasurements[index];
    }
    if (overflow().block == nullptr) {
      overflow().block = std::make_unique<NodeMeasureOverflow::Block>();
    }
    return (*overflow().block)[index - InlineCachedMeasurements];
  }

  const CachedMeasurement& cachedMeasurement(uint32_t index) const {
    static const CachedMeasurement kEmpty{};
    if (index < static_cast<uint32_t>(InlineCachedMeasurements)) {
      return cache().inlineMeasurements[index];
    }
    return overflow().block != nullptr ? (*overflow().block)[index - InlineCachedMeasurements]
                                      : kEmpty;
  }

  CachedMeasurement& cachedLayout() {
    return cache().cachedLayout;
  }
  const CachedMeasurement& cachedLayout() const {
    return cache().cachedLayout;
  }

  // Box.
  Direction direction() const {
    return box().direction();
  }
  void setDirection(Direction direction) {
    box().setDirection(direction);
  }
  bool hadOverflow() const {
    return box().hadOverflow();
  }
  void setHadOverflow(bool hadOverflow) {
    box().setHadOverflow(hadOverflow);
  }
  float measuredDimension(Dimension axis) const {
    return box().measuredDimension(axis);
  }
  void setMeasuredDimension(Dimension axis, float dimension) {
    box().setMeasuredDimension(axis, dimension);
  }
  float margin(PhysicalEdge physicalEdge) const {
    return box().margin(physicalEdge);
  }
  void setMargin(PhysicalEdge physicalEdge, float dimension) {
    box().setMargin(physicalEdge, dimension);
  }
  float border(PhysicalEdge physicalEdge) const {
    return box().border(physicalEdge);
  }
  void setBorder(PhysicalEdge physicalEdge, float dimension) {
    box().setBorder(physicalEdge, dimension);
  }
  float padding(PhysicalEdge physicalEdge) const {
    return box().padding(physicalEdge);
  }
  void setPadding(PhysicalEdge physicalEdge, float dimension) {
    box().setPadding(physicalEdge, dimension);
  }

  // Result.
  float dimension(Dimension axis) const {
    return result().dimension(axis);
  }
  void setDimension(Dimension axis, float dimension) {
    result().setDimension(axis, dimension);
  }
  float position(PhysicalEdge physicalEdge) const {
    return result().position(physicalEdge);
  }
  void setPosition(PhysicalEdge physicalEdge, float dimension) {
    result().setPosition(physicalEdge, dimension);
  }

  // Flex line index (the parent's line building).
  uint32_t lineIndex() const {
    return flexState().lineIndex;
  }
  void setLineIndex(uint32_t value) {
    flexState().lineIndex = value;
  }

 private:
  NodeLayoutResult& result() const {
    return nodeGroup<NodeHotGroup>(hot_).result;
  }
  NodeLayoutBox& box() const {
    return nodeGroup<NodeBoxGroup>(hot_).box;
  }
  NodeFlexState& flexState() const {
    return nodeGroup<NodeFlexGroup>(hot_).flexState;
  }
  NodeMeasureStamp& stamp() const {
    return nodeGroup<NodeFlexGroup>(hot_).stamp;
  }
  NodeMeasureCache& cache() const {
    return nodeGroup<NodeCacheGroup>(hot_).cache;
  }
  NodeMeasureOverflow& overflow() const {
    return nodeGroup<NodeRareGroup>(hot_).overflow;
  }

  void* hot_;
};

} // namespace facebook::yoga
