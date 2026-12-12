/*
 * Tessera patch (fourteenth, third_party/yoga/PATCHES.md): new file, not part of upstream Yoga.
 * Tessera patch (seventeenth) extends the keep to row direction; see below.
 *
 * A column container with thousands of children is dirty whenever one child below it is, and the
 * flex pass then visits every child again (flex basis, line, free space, position, layout): seven
 * cache lines a child, several passes a frame. When the dirty children are *size-stable* the pass
 * cannot produce anything new, so it is skipped and only the dirty children are laid out in place.
 *
 * A dirty child is size-stable when its size is decided by the constraints its owner gives it and
 * not by its content: no measure function, its own style unchanged, and every call since its cache
 * was last reset asked for an exact size in both axes (sizing mode StretchFit; a StretchFit node's
 * measured size is its available size bounded by its style, whatever its children). The owner is
 * skippable when it is dirty only because such children are (neither its style nor its child list
 * changed), is called again with the arguments of its last pass (so its cached result applies and
 * the constraints it gives each child are the same), and has nothing that depends on the content of
 * a child: a plain no-wrap container with no percentage lengths and no absolute descendant under a
 * dirty child. A dirty display:contents child (a component wrapper) is looked through, and reset as the
 * full pass resets it when the layout call keeps the pass.
 *
 * Seventeenth (row direction): the same invariants, plus the one row-only term -- baseline
 * alignment. A row owner places a baseline-aligned child by its baseline (steps 6 and 8 of
 * calculateLayoutImpl), and calculateBaseline reads through the child's subtree, so a keep for a
 * row owner requires that no child is baseline aligned (isBaselineLayout of the owner is false)
 * and no node under a dirty child carries a baseline (no baseline function, no reference
 * baseline). A column has no baseline alignment at all, so the extension is inert there. Wrap
 * rows are not kept: align-content and the line-break pass rewrite positions even when every
 * item size is stable.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include <yoga/node/Node.h>

namespace facebook::yoga {

// A dirty layout child (an item), or a dirty display:contents node on the way down to one.
struct DirtyEntry {
  Node* node;
  bool contents;
};

// A parent with more dirty children than this runs the full pass: most of its children changed, and
// the pass visits them anyway.
constexpr size_t kMaxDirtyChildren = 1024;

// Entries are pushed on one stack per thread, so a kept pass that lays out a dirty child which keeps
// its own pass in turn has a region of its own, and nothing is allocated once the stack has grown.
using DirtyStack = std::vector<DirtyEntry>;
DirtyStack& dirtyStack();

// What the full pass does to a display:contents child before it lays anything out: an empty layout,
// a new-layout mark, and clean. `clean` false leaves the dirty flag for the layout call that follows.
void resetContentsNode(Node* node, bool clean);

// The checks that depend on the parent alone.
bool canKeepCleanChildren(const Node* parent);

// Appends the dirty layout children of `parent` to `out` (through dirty display:contents children,
// whose own style and child list must be unchanged) and checks each is size-stable (and, for a layout
// pass, that its last layout call can be repeated). False: run the full pass; nothing was changed, and
// the caller truncates `out` to its old size.
bool collectKeepableDirtyChildren(
    Node* parent,
    bool performLayout,
    DirtyStack& out);

// Tests switch the optimization off to compare a pass that keeps against one that does not.
void setCleanChildrenEnabled(bool enabled);

// Counters for tests: passes skipped, and dirty children laid out in place by a skipped pass.
uint64_t cleanChildrenKeeps();
uint64_t cleanChildrenRelayouts();
void countCleanChildrenKeep(size_t relaidOut);

} // namespace facebook::yoga
