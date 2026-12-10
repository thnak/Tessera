/*
 * Tessera local patch (sixteenth): NodeStyleInsets.
 *
 * One role of a yoga::Node: the position insets (left, top, ...) and the gaps of the style. See third_party/yoga/PATCHES.md (patch 16) and
 * docs/design/node-cache-line-groups.md for the role table and who reads and writes it.
 */

#pragma once

#include <array>

#include <yoga/enums/Gutter.h>
#include <yoga/style/StyleValueHandle.h>
#include <yoga/style/role/NodeStyleBox.h>

namespace facebook::yoga {

using StyleGutters = std::array<StyleValueHandle, ordinalCount<Gutter>()>;

// 24 bytes.
struct NodeStyleInsets {
  StyleEdges position{};
  StyleGutters gap{};
};

static_assert(sizeof(NodeStyleInsets) <= 64, "a node role must fit one cache line");

} // namespace facebook::yoga
