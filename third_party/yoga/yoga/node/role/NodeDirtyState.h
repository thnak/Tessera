/*
 * Tessera local patch (sixteenth): NodeDirtyState.
 *
 * One role of a yoga::Node: the dirty flags, why the node is dirty, and the "new layout" and "descendant touched" marks. See third_party/yoga/PATCHES.md (patch 16) and
 * docs/design/node-cache-line-groups.md for the role table and who reads and writes it.
 */

#pragma once

namespace facebook::yoga {

// Nine bits. Written by markDirty/propagateDirty/setDirty, the layout (hasNewLayout, noAbsoluteBelow,
// sawInexactCall) and the box walk (descendantTouched); read by every pass that decides whether to
// visit a node. `styleChanged` / `childListChanged` are patch 14: why the node is dirty.
struct NodeDirtyState {
  bool hasNewLayout : 1 = true;
  bool isReferenceBaseline : 1 = false;
  bool isDirty : 1 = true;
  bool alwaysFormsContainingBlock : 1 = false;
  bool noAbsoluteBelow : 1 = false;
  bool descendantTouched : 1 = true;
  bool styleChanged : 1 = true;
  bool childListChanged : 1 = true;
  // Some call since the cache was last reset asked for a size that depends on the content (patch 14).
  bool sawInexactCall : 1 = false;
};

static_assert(sizeof(NodeDirtyState) <= 64, "a node role must fit one cache line");

} // namespace facebook::yoga
