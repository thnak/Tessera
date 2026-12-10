/*
 * Tessera local patch (sixteenth): NodeMeasureCache.
 *
 * One role of a yoga::Node: the last layout call and the first measurement calls of a node. See third_party/yoga/PATCHES.md (patch 16) and
 * docs/design/node-cache-line-groups.md for the role table and who reads and writes it.
 */

#pragma once

#include <array>
#include <cstdint>

#include <yoga/node/CachedMeasurement.h>

namespace facebook::yoga {

// "Same arguments as last time" memory: the layout cache that lets a clean node answer without
// working. Two entries live inline (patch 4); the rest are in NodeMeasureOverflow. 60 bytes.
struct NodeMeasureCache {
  static constexpr int32_t InlineCachedMeasurements = 2;

  CachedMeasurement cachedLayout{};
  std::array<CachedMeasurement, InlineCachedMeasurements> inlineMeasurements = {};
};

static_assert(sizeof(NodeMeasureCache) <= 64, "a node role must fit one cache line");

} // namespace facebook::yoga
