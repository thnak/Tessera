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
#include <yoga/numeric/FloatOptional.h>

namespace facebook::yoga {

struct LayoutResults {
  // This value was chosen based on empirical data:
  // 98% of analyzed layouts require less than 8 entries.
  //
  // Tessera patch: upstream is 8. A container with thousands of children that a dirty ancestor
  // re-measures under about ten different constraints per frame (flex-basis, grow and stretch
  // passes) cycles an 8-slot cache forever, so every pass misses and walks every child again; at
  // 12k nodes that was ~11.7k cache hits and ~3.6 ms per frame. 16 slots hold the whole set.
  static constexpr int32_t MaxCachedMeasurements = 16;
  // Tessera patch: only the first InlineCachedMeasurements entries live in the node. A node that
  // is measured under one or two constraints (every leaf, and nearly every container) never grows
  // the rest, which were 336 of the 776 bytes a node cost; the container that cycles ten different
  // constraints still gets all 16, from one lazy block. Behaviour is the 16-slot cache above.
  static constexpr int32_t InlineCachedMeasurements = 2;

  uint32_t computedFlexBasisGeneration = 0;
  FloatOptional computedFlexBasis = {};

  // Instead of recomputing the entire layout every single time, we cache some
  // information to break early when nothing changed
  uint32_t generationCount = 0;
  uint32_t configVersion = 0;
  // Tessera patch: the four one-byte fields share one 4-byte slot (they were three 4-byte slots
  // and a padded bitfield). The next-slot index is below MaxCachedMeasurements.
  Direction lastOwnerDirection = Direction::Inherit;
  uint8_t nextCachedMeasurementsIndex = 0;

 private:
  Direction direction_ : bitCount<Direction>() = Direction::Inherit;
  bool hadOverflow_ : 1 = false;
  // Tessera patch (fourteenth): some call since the cache was last reset asked this node for a size
  // that depends on its content (a sizing mode other than StretchFit in either axis).
  bool sawInexactCall_ : 1 = false;

 public:
  bool sawInexactCall() const {
    return sawInexactCall_;
  }
  void setSawInexactCall(bool value) {
    sawInexactCall_ = value;
  }

  // Slot `index` (< MaxCachedMeasurements). The writer grows the lazy block on first use of a slot
  // past the inline ones; the reader only ever asks for a slot that was written since the last
  // reset, and answers a default entry for any other.
  CachedMeasurement& cachedMeasurementForWrite(uint32_t index) {
    if (index < static_cast<uint32_t>(InlineCachedMeasurements)) {
      return inlineMeasurements_[index];
    }
    if (overflow_.block == nullptr) {
      overflow_.block = std::make_unique<OverflowBlock>();
    }
    return (*overflow_.block)[index - InlineCachedMeasurements];
  }

  const CachedMeasurement& cachedMeasurement(uint32_t index) const {
    static const CachedMeasurement kEmpty{};
    if (index < static_cast<uint32_t>(InlineCachedMeasurements)) {
      return inlineMeasurements_[index];
    }
    return overflow_.block != nullptr ? (*overflow_.block)[index - InlineCachedMeasurements]
                                      : kEmpty;
  }

  CachedMeasurement cachedLayout{};

  Direction direction() const {
    return direction_;
  }

  void setDirection(Direction direction) {
    direction_ = direction;
  }

  bool hadOverflow() const {
    return hadOverflow_;
  }

  void setHadOverflow(bool hadOverflow) {
    hadOverflow_ = hadOverflow;
  }

  float dimension(Dimension axis) const {
    return dimensions_[yoga::to_underlying(axis)];
  }

  void setDimension(Dimension axis, float dimension) {
    dimensions_[yoga::to_underlying(axis)] = dimension;
  }

  float measuredDimension(Dimension axis) const {
    return measuredDimensions_[yoga::to_underlying(axis)];
  }

  void setMeasuredDimension(Dimension axis, float dimension) {
    measuredDimensions_[yoga::to_underlying(axis)] = dimension;
  }

  float position(PhysicalEdge physicalEdge) const {
    return position_[yoga::to_underlying(physicalEdge)];
  }

  void setPosition(PhysicalEdge physicalEdge, float dimension) {
    position_[yoga::to_underlying(physicalEdge)] = dimension;
  }

  float margin(PhysicalEdge physicalEdge) const {
    return margin_[yoga::to_underlying(physicalEdge)];
  }

  void setMargin(PhysicalEdge physicalEdge, float dimension) {
    margin_[yoga::to_underlying(physicalEdge)] = dimension;
  }

  float border(PhysicalEdge physicalEdge) const {
    return border_[yoga::to_underlying(physicalEdge)];
  }

  void setBorder(PhysicalEdge physicalEdge, float dimension) {
    border_[yoga::to_underlying(physicalEdge)] = dimension;
  }

  float padding(PhysicalEdge physicalEdge) const {
    return padding_[yoga::to_underlying(physicalEdge)];
  }

  void setPadding(PhysicalEdge physicalEdge, float dimension) {
    padding_[yoga::to_underlying(physicalEdge)] = dimension;
  }

  bool operator==(LayoutResults layout) const;
  bool operator!=(LayoutResults layout) const {
    return !(*this == layout);
  }

 private:
  using OverflowBlock =
      std::array<CachedMeasurement, MaxCachedMeasurements - InlineCachedMeasurements>;
  // Deep-copies, so a LayoutResults keeps the value semantics it always had.
  struct Overflow {
    std::unique_ptr<OverflowBlock> block;
    Overflow() = default;
    Overflow(const Overflow& other)
        : block(other.block ? std::make_unique<OverflowBlock>(*other.block) : nullptr) {}
    Overflow& operator=(const Overflow& other) {
      if (this != &other) {
        block = other.block ? std::make_unique<OverflowBlock>(*other.block) : nullptr;
      }
      return *this;
    }
    Overflow(Overflow&&) noexcept = default;
    Overflow& operator=(Overflow&&) noexcept = default;
  };
  std::array<CachedMeasurement, InlineCachedMeasurements> inlineMeasurements_ = {};
  Overflow overflow_;

  std::array<float, 2> dimensions_ = {{YGUndefined, YGUndefined}};
  std::array<float, 2> measuredDimensions_ = {{YGUndefined, YGUndefined}};
  std::array<float, 4> position_ = {};
  std::array<float, 4> margin_ = {};
  std::array<float, 4> border_ = {};
  std::array<float, 4> padding_ = {};
};

} // namespace facebook::yoga
