/*
 * Tessera local patch (sixteenth): NodeMeasureOverflow.
 *
 * One role of a yoga::Node: the lazily allocated rest of the measurement cache. See third_party/yoga/PATCHES.md (patch 16) and
 * docs/design/node-cache-line-groups.md for the role table and who reads and writes it.
 */

#pragma once

#include <array>
#include <memory>

#include <yoga/node/CachedMeasurement.h>
#include <yoga/node/role/NodeMeasureCache.h>

namespace facebook::yoga {

// A container that is measured under many constraints gets the other 14 slots from one block; a leaf
// never allocates it. Deep-copies, so a layout keeps the value semantics it always had. 8 bytes.
struct NodeMeasureOverflow {
  static constexpr int32_t MaxCachedMeasurements = 16;
  using Block = std::array<CachedMeasurement,
                           MaxCachedMeasurements - NodeMeasureCache::InlineCachedMeasurements>;

  std::unique_ptr<Block> block;

  NodeMeasureOverflow() = default;
  NodeMeasureOverflow(const NodeMeasureOverflow& other)
      : block(other.block ? std::make_unique<Block>(*other.block) : nullptr) {}
  NodeMeasureOverflow& operator=(const NodeMeasureOverflow& other) {
    if (this != &other) {
      block = other.block ? std::make_unique<Block>(*other.block) : nullptr;
    }
    return *this;
  }
  NodeMeasureOverflow(NodeMeasureOverflow&&) noexcept = default;
  NodeMeasureOverflow& operator=(NodeMeasureOverflow&&) noexcept = default;
};

static_assert(sizeof(NodeMeasureOverflow) <= 64, "a node role must fit one cache line");

} // namespace facebook::yoga
