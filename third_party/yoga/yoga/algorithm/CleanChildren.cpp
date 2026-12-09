/*
 * Tessera patch (fourteenth): see CleanChildren.h.
 */

#include <atomic>

#include <yoga/algorithm/AbsoluteLayout.h>
#include <yoga/algorithm/CleanChildren.h>
#include <yoga/algorithm/FlexDirection.h>
#include <yoga/algorithm/SizingMode.h>
#include <yoga/enums/Dimension.h>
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

bool sizeStable(const Node* owner, Node* child, bool performLayout) {
  if (child->getOwner() != owner || child->hasMeasureFunc() ||
      child->styleChanged() || child->getLayout().sawInexactCall()) {
    return false;
  }
  const Style& style = child->style();
  if (style.display() != Display::Flex ||
      style.positionType() == PositionType::Absolute) {
    return false;
  }
  if (performLayout) {
    // The layout call is repeated with the arguments of the last one: both axes exact and defined.
    const CachedMeasurement& last = child->getLayout().cachedLayout;
    if (last.widthSizingMode != SizingMode::StretchFit ||
        last.heightSizingMode != SizingMode::StretchFit ||
        !(last.availableWidth >= 0.0f) || !(last.availableHeight >= 0.0f)) {
      return false;
    }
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
  // A column has no baseline alignment, a no-wrap container has one line.
  if (!isColumn(style.flexDirection()) || style.flexWrap() != Wrap::NoWrap ||
      style.display() != Display::Flex) {
    return false;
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
  node->getLayout() = {};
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
