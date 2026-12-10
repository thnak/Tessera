/*
 * Tessera local patch (sixteenth): NodeStyleSize.
 *
 * One role of a yoga::Node: the size constraints of the style: dimensions, min, max and aspect ratio. See third_party/yoga/PATCHES.md (patch 16) and
 * docs/design/node-cache-line-groups.md for the role table and who reads and writes it.
 */

#pragma once

#include <array>

#include <yoga/enums/Dimension.h>
#include <yoga/style/StyleValueHandle.h>

namespace facebook::yoga {

using StyleDimensions = std::array<StyleValueHandle, ordinalCount<Dimension>()>;

// 14 bytes of handles; the lengths themselves are in the shared StyleValuePool when not inline.
struct NodeStyleSize {
  StyleDimensions dimensions{StyleValueHandle::ofAuto(), StyleValueHandle::ofAuto()};
  StyleDimensions minDimensions{};
  StyleDimensions maxDimensions{};
  StyleValueHandle aspectRatio{};
};

static_assert(sizeof(NodeStyleSize) <= 64, "a node role must fit one cache line");

} // namespace facebook::yoga
