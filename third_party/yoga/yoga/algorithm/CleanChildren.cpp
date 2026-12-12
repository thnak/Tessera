/*
 * Tessera patch (fourteenth): see CleanChildren.h.
 */

#include <atomic>

#include <yoga/algorithm/AbsoluteLayout.h>
#include <yoga/algorithm/Align.h>
#include <yoga/algorithm/Baseline.h>
#include <yoga/algorithm/CleanChildren.h>
#include <yoga/algorithm/FlexDirection.h>
#include <yoga/algorithm/SizingMode.h>
#include <yoga/enums/Dimension.h>
#include <yoga/enums/Justify.h>
#include <yoga/enums/PositionType.h>
#include <yoga/enums/Display.h>
#include <yoga/enums/Edge.h>
#include <yoga/enums/Gutter.h>
#include <yoga/enums/Unit.h>
#include <yoga/enums/Wrap.h>

namespace facebook::yoga {

namespace {

std::atomic<uint64_t> gKeeps{0};
std::atomic<uint64_t> gRelayouts{0};
std::atomic<bool> gEnabled{true};

bool percent(const Style::Length& length) {
  return length.unit() == Unit::Percent;
}

// A length that resolves against the owner's size changes when the owner's size does, and the
// owner's size is not part of the cache key.
bool usesPercentages(const Style& style) {
  for (const auto edge : ordinals<Edge>()) {
    if (percent(style.margin(edge)) || percent(style.padding(edge))) {
      return true;
    }
  }
  for (const auto gutter : ordinals<Gutter>()) {
    if (percent(style.gap(gutter))) {
      return true;
    }
  }
  // The node's own width, height and position are resolved by its owner; a no-wrap pass reads only
  // its limits.
  for (const auto dimension : ordinals<Dimension>()) {
    if (percent(style.minDimension(dimension)) ||
        percent(style.maxDimension(dimension))) {
      return true;
    }
  }
  return false;
}

// Tessera patch (seventeenth): no node in this subtree carries a baseline that a row owner's
// steps 6/8 could read -- no baseline function and no reference-baseline node. The walk stops
// at the first hit; a clean subtree is walked too, because the gate cannot yet know which
// child is dirty without reading the dirty bits it is about to scan anyway.
bool subtreeHasNoBaseline(const Node* node) {
  if (node->hasBaselineFunc() || node->isReferenceBaseline()) {
    return false;
  }
  for (Node* child : node->getChildren()) {
    if (!subtreeHasNoBaseline(child)) {
      return false;
    }
  }
  return true;
}

bool sizeStable(const Node* owner, Node* child, bool performLayout) {
  if (child->getOwner() != owner || child->hasMeasureFunc() ||
      child->styleChanged() || child->sawInexactCall()) {
    return false;
  }
  const Style& style = child->style();
  if (style.display() != Display::Flex ||
      style.positionType() == PositionType::Absolute) {
    return false;
  }
  if (performLayout) {
    // The layout call is repeated with the arguments of the last one: both axes exact and defined.
    const CachedMeasurement& last = child->getLayout().cachedLayout();
    if (last.widthSizingMode != SizingMode::StretchFit ||
        last.heightSizingMode != SizingMode::StretchFit ||
        !(last.availableWidth >= 0.0f) || !(last.availableHeight >= 0.0f)) {
      return false;
    }
  }
  // Tessera patch (seventeenth): a row owner reads a dirty child's baselines (which live in
  // its subtree) even when no child is baseline aligned itself. The subtree walk matches the
  // hasNoAbsoluteDescendant walk.
  if (!subtreeHasNoBaseline(child)) {
    return false;
  }
  return hasNoAbsoluteDescendant(child);
}

} // namespace

void setCleanChildrenEnabled(bool enabled) {
  gEnabled.store(enabled, std::memory_order_relaxed);
}

bool canKeepCleanChildren(const Node* parent) {
  if (!gEnabled.load(std::memory_order_relaxed) || parent->hasMeasureFunc() || parent->styleChanged() ||
      parent->childListChanged()) {
    return false;
  }
  const Style& style = parent->style();
  // A no-wrap container has one line. Wrap stays excluded in both directions: align-content and
  // the line-break pass rewrite positions even when every item size is stable.
  if (style.flexWrap() != Wrap::NoWrap || style.display() != Display::Flex) {
    return false;
  }
  // Tessera patch (seventeenth): row direction is kept under the same invariants as a column.
  // The only row-only term is baseline alignment: it reads a child's baseline and measured
  // height to place it (steps 6 and 8), which a dirty child can change without changing its
  // size. A column never baselines a child (isBaselineLayout is false, resolveChildAlignment
  // maps Baseline to FlexStart), so the check is inert there and exact for rows: no baseline
  // alignment anywhere in the owner, and no baseline function or reference-baseline child
  // below a dirty child, whose baseline a step-8 walk could read through its subtree.
  if (!isColumn(style.flexDirection())) {
    // Tessera patch (seventeenth): space distribution is recomputed from the line's free
    // space, which is read from every item's size. A size-stable item's size cannot change,
    // but a size-stable item asked for StretchFit under a sizing mode that is not exact in
    // the row's cross axis (the in-place relayout restores the last call's modes), or a
    // dirty item whose last layout call was not both-axes StretchFit, can carry a size the
    // cached pass computed differently. Excluding the space values keeps the keep exactly
    // the cases where positions are a pure function of sizes the gate already proved stable:
    // flex-start, center and flex-end all place from the same total.
    const Justify justify = style.justifyContent();
    if (justify == Justify::SpaceBetween || justify == Justify::SpaceAround ||
        justify == Justify::SpaceEvenly) {
      return false;
    }
    if (isBaselineLayout(parent)) {
      return false;
    }
    for (Node* child : parent->getChildren()) {
      if (child->isDirty()) {
        // Only dirty subtrees can change a baseline under the owner, and the full scan is
        // the price of the keep either way (patch 14 already scans for dirty children).
        if (!subtreeHasNoBaseline(child)) {
          return false;
        }
      }
    }
  }
  return !usesPercentages(style);
}

namespace {

bool collectUnder(Node* owner, bool performLayout, DirtyStack& out, size_t limit) {
  for (Node* child : owner->getChildren()) {
    if (!child->isDirty()) {
      continue;
    }
    if (child->style().display() == Display::Contents) {
      // Its children are the parent's layout children; it is only a place to look.
      if (child->getOwner() != owner || child->styleChanged() ||
          child->childListChanged() || out.size() >= limit) {
        return false;
      }
      out.push_back({child, true});
      if (!collectUnder(child, performLayout, out, limit)) {
        return false;
      }
      continue;
    }
    if (out.size() >= limit || !sizeStable(owner, child, performLayout)) {
      return false;
    }
    out.push_back({child, false});
  }
  return true;
}

} // namespace

bool collectKeepableDirtyChildren(
    Node* parent,
    bool performLayout,
    DirtyStack& out) {
  return collectUnder(parent, performLayout, out, out.size() + kMaxDirtyChildren);
}

DirtyStack& dirtyStack() {
  thread_local DirtyStack stack;
  return stack;
}

void resetContentsNode(Node* node, bool clean) {
  node->resetLayout();
  node->setLayoutDimension(0, Dimension::Width);
  node->setLayoutDimension(0, Dimension::Height);
  node->setHasNewLayout(true);
  if (clean) {
    node->setDirty(false);
  }
  node->cloneChildrenIfNeeded();
}

uint64_t cleanChildrenKeeps() {
  return gKeeps.load(std::memory_order_relaxed);
}

uint64_t cleanChildrenRelayouts() {
  return gRelayouts.load(std::memory_order_relaxed);
}

void countCleanChildrenKeep(size_t relaidOut) {
  gKeeps.fetch_add(1, std::memory_order_relaxed);
  gRelayouts.fetch_add(relaidOut, std::memory_order_relaxed);
}

} // namespace facebook::yoga
