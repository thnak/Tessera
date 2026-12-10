/*
 * Tessera local patch (sixteenth): NodeMeasureStamp.
 *
 * One role of a yoga::Node: what the measurement cache was computed under: config version, owner direction and fill count. See third_party/yoga/PATCHES.md (patch 16) and
 * docs/design/node-cache-line-groups.md for the role table and who reads and writes it.
 */

#pragma once

#include <cstdint>

#include <yoga/enums/Direction.h>

namespace facebook::yoga {

// Compared on every entry to the layout; written when a result is stored. 8 bytes.
struct NodeMeasureStamp {
  uint32_t configVersion = 0;
  Direction lastOwnerDirection = Direction::Inherit;
  // Below LayoutResults::MaxCachedMeasurements.
  uint8_t nextCachedMeasurementsIndex = 0;
};

static_assert(sizeof(NodeMeasureStamp) <= 64, "a node role must fit one cache line");

} // namespace facebook::yoga
