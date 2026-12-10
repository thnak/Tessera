/*
 * Tessera local patch (sixteenth): NodeCallbacks.
 *
 * One role of a yoga::Node: the embedder callbacks: measure, baseline and dirtied. See third_party/yoga/PATCHES.md (patch 16) and
 * docs/design/node-cache-line-groups.md for the role table and who reads and writes it.
 */

#pragma once

#include <yoga/Yoga.h>

namespace facebook::yoga {

// Set by the embedder, read when a leaf is measured, a baseline asked, or a node becomes dirty.
// 24 bytes.
struct NodeCallbacks {
  YGMeasureFunc measureFunc = nullptr;
  YGBaselineFunc baselineFunc = nullptr;
  YGDirtiedFunc dirtiedFunc = nullptr;
};

static_assert(sizeof(NodeCallbacks) <= 64, "a node role must fit one cache line");

} // namespace facebook::yoga
