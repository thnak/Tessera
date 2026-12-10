/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <cstdint>
#include <cstdio>
#include <vector>

#include <yoga/Yoga.h>
#include <yoga/node/LayoutableChildren.h>
#include <yoga/node/NodeArena.h>

#include <yoga/config/Config.h>
#include <yoga/enums/Dimension.h>
#include <yoga/enums/Direction.h>
#include <yoga/enums/Edge.h>
#include <yoga/enums/Errata.h>
#include <yoga/enums/MeasureMode.h>
#include <yoga/enums/NodeType.h>
#include <yoga/enums/PhysicalEdge.h>
#include <yoga/node/LayoutResults.h>
#include <yoga/node/role/NodeCallbacks.h>
#include <yoga/node/role/NodeContext.h>
#include <yoga/node/role/NodeDirtyState.h>
#include <yoga/node/role/NodeResolvedSize.h>
#include <yoga/node/role/NodeTreeLinks.h>
#include <yoga/style/Style.h>

// Tag struct used to form the opaque YGNodeRef for the public C API
struct YGNode {};

namespace facebook::yoga {

class YG_EXPORT Node : public ::YGNode {
 public:
  using LayoutableChildren = yoga::LayoutableChildren<Node>;
  Node();
  explicit Node(const Config* config);

  // Local patch (NodeArena.h): nodes come from slab chunks, huge-page backed once a tree has size.
  static void* operator new(std::size_t size) {
    return detail::allocateNode(size);
  }
  static void operator delete(void* node, std::size_t size) noexcept {
    detail::deallocateNode(node, size);
  }

  Node(Node&& node) noexcept;

  // Does not expose true value semantics, as children are not cloned eagerly.
  // Should we remove this?
  Node(const Node& node) = default;

  // assignment means potential leaks of existing children, or alternatively
  // freeing unowned memory, double free, or freeing stack memory.
  Node& operator=(const Node&) = delete;

  // Getters
  void* getContext() const {
    return ctx().context;
  }

  bool alwaysFormsContainingBlock() const {
    return dirtyState().alwaysFormsContainingBlock;
  }

  bool getHasNewLayout() const {
    return dirtyState().hasNewLayout;
  }

  NodeType getNodeType() const {
    return ctx().nodeType;
  }

  bool hasMeasureFunc() const noexcept {
    return callbacks().measureFunc != nullptr;
  }

  YGSize measure(
      float availableWidth,
      MeasureMode widthMode,
      float availableHeight,
      MeasureMode heightMode);

  bool hasBaselineFunc() const noexcept {
    return callbacks().baselineFunc != nullptr;
  }

  float baseline(float width, float height) const;

  float dimensionWithMargin(FlexDirection axis, float widthSize);

  bool isLayoutDimensionDefined(FlexDirection axis);

  /**
   * Whether the node has a "definite length" along the given axis.
   * https://www.w3.org/TR/css-sizing-3/#definite
   */
  inline bool hasDefiniteLength(Dimension dimension, float ownerSize) {
    auto usedValue = getProcessedDimension(dimension).resolve(ownerSize);
    return usedValue.isDefined() && usedValue.unwrap() >= 0.0f;
  }

  bool hasErrata(Errata errata) const {
    return ctx().config->hasErrata(errata);
  }

  YGDirtiedFunc getDirtiedFunc() const {
    return callbacks().dirtiedFunc;
  }

  // For Performance reasons passing as reference.
  Style& style() {
    return style_;
  }

  const Style& style() const {
    return style_;
  }

  // For Performance reasons passing as reference.
  LayoutResults& getLayout() {
    return layout_;
  }

  const LayoutResults& getLayout() const {
    return layout_;
  }

  size_t getLineIndex() const {
    return layout_.lineIndex();
  }

  bool isReferenceBaseline() const {
    return dirtyState().isReferenceBaseline;
  }

  // returns the Node that owns this Node. An owner is used to identify
  // the YogaTree that a Node belongs to. This method will return the parent
  // of the Node when a Node only belongs to one YogaTree or nullptr when
  // the Node is shared between two or more YogaTrees.
  Node* getOwner() const {
    return links().owner;
  }

  const std::vector<Node*>& getChildren() const {
    return links().children;
  }

  Node* getChild(size_t index) const {
    return links().children.at(index);
  }

  size_t getChildCount() const {
    return links().children.size();
  }

  LayoutableChildren getLayoutChildren() const {
    return LayoutableChildren(this);
  }

  size_t getLayoutChildCount() const {
    if (ctx().contentsChildrenCount == 0) {
      return links().children.size();
    } else {
      size_t count = 0;
      for (auto iter = getLayoutChildren().begin();
           iter != getLayoutChildren().end();
           iter++) {
        count++;
      }
      return count;
    }
  }

  const Config* getConfig() const {
    return ctx().config;
  }

  bool isDirty() const {
    return dirtyState().isDirty;
  }

  Style::Length getProcessedDimension(Dimension dimension) const {
    return resolvedSize().dimensions[static_cast<size_t>(dimension)];
  }

  FloatOptional getResolvedDimension(
      Direction direction,
      Dimension dimension,
      float referenceLength,
      float ownerWidth) const {
    FloatOptional value =
        getProcessedDimension(dimension).resolve(referenceLength);
    if (style_.boxSizing() == BoxSizing::BorderBox) {
      return value;
    }

    FloatOptional dimensionPaddingAndBorder =
        FloatOptional{style_.computePaddingAndBorderForDimension(
            direction, dimension, ownerWidth)};

    return value +
        (dimensionPaddingAndBorder.isDefined() ? dimensionPaddingAndBorder
                                               : FloatOptional{0.0});
  }

  // Setters

  void setContext(void* context) {
    ctx().context = context;
  }

  void setAlwaysFormsContainingBlock(bool alwaysFormsContainingBlock) {
    dirtyState().alwaysFormsContainingBlock = alwaysFormsContainingBlock;
  }

  void setHasNewLayout(bool hasNewLayout) {
    dirtyState().hasNewLayout = hasNewLayout;
    if (hasNewLayout) {
      markOwnersTouched();
    }
  }

  // Local patch (docs/specs/dependencies.md): "a descendant raised hasNewLayout since the flag was
  // last cleared". Raising hasNewLayout marks the node's owners, stopping at the first owner already
  // marked (its owners are marked too), so a layout that revisits thousands of siblings pays one
  // walk up. A reader that clears flags top-down - the box walk reads a node, then its children,
  // then clears this flag - can skip every subtree whose flag is clear instead of visiting each node
  // to find nothing: 12 000 nodes of a one-text frame. A new node starts marked.
  bool descendantTouched() const {
    return dirtyState().descendantTouched;
  }
  void clearDescendantTouched() {
    dirtyState().descendantTouched = false;
  }
  void markOwnersTouched() {
    for (Node* up = links().owner; up != nullptr && !up->dirtyState().descendantTouched; up = up->links().owner) {
      up->dirtyState().descendantTouched = true;
    }
  }

  void setNodeType(NodeType nodeType) {
    ctx().nodeType = nodeType;
  }

  void setMeasureFunc(YGMeasureFunc measureFunc);

  void setBaselineFunc(YGBaselineFunc baseLineFunc) {
    callbacks().baselineFunc = baseLineFunc;
  }

  void setDirtiedFunc(YGDirtiedFunc dirtiedFunc) {
    callbacks().dirtiedFunc = dirtiedFunc;
  }

  void setStyle(const Style& style) {
    noteDisplayChange(style_.display(), style.display());
    style_ = style;
  }

  // Tessera patch (thirteenth): the owner's display:contents count must follow a child whose
  // display changes in place (it was only maintained when a child was inserted or removed), so the
  // count can stand in for reading every child's display. Called after the new display is known.
  void noteDisplayChange(Display before, Display after) {
    if (links().owner != nullptr && (before == Display::Contents) != (after == Display::Contents)) {
      if (after == Display::Contents) {
        links().owner->ctx().contentsChildrenCount++;
      } else {
        links().owner->ctx().contentsChildrenCount--;
      }
    }
  }

  uint32_t getContentsChildrenCount() const {
    return ctx().contentsChildrenCount;
  }

  // Forgets every computed result (what `setLayout({})` did): position, size, flex basis, caches and
  // the inexact-call mark. The flex line index is scratch of the parent's pass, not a result, and
  // stays.
  void resetLayout() {
    const auto lineIndex = layout_.lineIndex();
    layout_ = LayoutResults{};
    layout_.setLineIndex(lineIndex);
    dirtyState().sawInexactCall = false;
  }

  bool sawInexactCall() const {
    return dirtyState().sawInexactCall;
  }
  void setSawInexactCall(bool value) {
    dirtyState().sawInexactCall = value;
  }

  void setLineIndex(size_t lineIndex) {
    layout_.setLineIndex(static_cast<uint32_t>(lineIndex));
  }

  void setIsReferenceBaseline(bool isReferenceBaseline) {
    dirtyState().isReferenceBaseline = isReferenceBaseline;
  }

  void setOwner(Node* owner) {
    links().owner = owner;
  }

  void setChildren(const std::vector<Node*>& children) {
    links().children = children;
  }

  // Tessera patch (YGNodeSpliceChildren): replaces the child list with `count` nodes, reusing the
  // vector's capacity, and corrects the display:contents count by the nodes that left and joined
  // (the caller counted them, so the surviving children are never read).
  void spliceChildren(
      Node* const* children,
      size_t count,
      uint32_t contentsDropped,
      uint32_t contentsAdded) {
    links().children.assign(children, children + count);
    ctx().contentsChildrenCount = ctx().contentsChildrenCount - contentsDropped + contentsAdded;
  }

  // TODO: rvalue override for setChildren

  void setConfig(Config* config);

  void setDirty(bool isDirty);

  // Local patch (docs/specs/dependencies.md): a cached "no descendant is absolutely positioned",
  // so step 11 of the layout (`layoutAbsoluteDescendants`) does not walk, and clone the children
  // of, every static subtree on every layout just to find nothing. It may only be set on a clean
  // node (a clean node has a clean subtree, the invariant Yoga's own layout cache rests on) and
  // `setDirty(true)` clears it, so any style or child edit below the node drops it.
  bool noAbsoluteBelow() const {
    return dirtyState().noAbsoluteBelow;
  }
  void setNoAbsoluteBelow(bool value) {
    dirtyState().noAbsoluteBelow = value;
  }
  void setLayoutLastOwnerDirection(Direction direction);
  void setLayoutComputedFlexBasis(FloatOptional computedFlexBasis);
  void setLayoutComputedFlexBasisGeneration(
      uint32_t computedFlexBasisGeneration);
  void setLayoutMeasuredDimension(float measuredDimension, Dimension dimension);
  void setLayoutHadOverflow(bool hadOverflow);
  void setLayoutDimension(float LengthValue, Dimension dimension);
  void setLayoutDirection(Direction direction);
  void setLayoutMargin(float margin, PhysicalEdge edge);
  void setLayoutBorder(float border, PhysicalEdge edge);
  void setLayoutPadding(float padding, PhysicalEdge edge);
  void setLayoutPosition(float position, PhysicalEdge edge);
  void setPosition(Direction direction, float ownerWidth, float ownerHeight);

  // Other methods
  Style::Length processFlexBasis() const;
  FloatOptional resolveFlexBasis(
      Direction direction,
      FlexDirection flexDirection,
      float referenceLength,
      float ownerWidth) const;
  void processDimensions();
  Direction resolveDirection(Direction ownerDirection);
  void clearChildren();
  /// Replaces the occurrences of oldChild with newChild
  void replaceChild(Node* oldChild, Node* newChild);
  void replaceChild(Node* child, size_t index);
  void insertChild(Node* child, size_t index);
  /// Removes the first occurrence of child
  bool removeChild(Node* child);
  void removeChild(size_t index);

  void cloneChildrenIfNeeded();
  // Own style, config or forced mark changed (sets `dirtyState().styleChanged`).
  void markDirtyAndPropagate();
  // The child list changed (sets `dirtyState().childListChanged`).
  void markChildListChangedAndPropagate();
  // Tessera patch (fourteenth): see CleanChildren.h.
  bool styleChanged() const {
    return dirtyState().styleChanged;
  }
  bool childListChanged() const {
    return dirtyState().childListChanged;
  }
  float resolveFlexGrow() const;
  float resolveFlexShrink() const;
  bool isNodeFlexible();
  void reset();

 private:
  void propagateDirty();

  // Used to allow resetting the node
  Node& operator=(Node&&) noexcept = default;

  float relativePosition(
      FlexDirection axis,
      Direction direction,
      float axisSize) const;

  void useWebDefaults() {
    style_.setFlexDirection(FlexDirection::Row);
    style_.setAlignContent(Align::Stretch);
  }

  // Role accessors (patch 16): the only way this class reaches its roles. A role is one
  // responsibility of at most one cache line (docs/design/node-cache-line-groups.md).
  NodeTreeLinks& links() {
    return links_;
  }
  const NodeTreeLinks& links() const {
    return links_;
  }
  NodeDirtyState& dirtyState() {
    return dirtyState_;
  }
  const NodeDirtyState& dirtyState() const {
    return dirtyState_;
  }
  NodeContext& ctx() {
    return ctx_;
  }
  const NodeContext& ctx() const {
    return ctx_;
  }
  NodeCallbacks& callbacks() {
    return callbacks_;
  }
  const NodeCallbacks& callbacks() const {
    return callbacks_;
  }
  NodeResolvedSize& resolvedSize() {
    return resolvedSize_;
  }
  const NodeResolvedSize& resolvedSize() const {
    return resolvedSize_;
  }

  NodeTreeLinks links_;
  NodeDirtyState dirtyState_;
  NodeContext ctx_;
  NodeCallbacks callbacks_;
  NodeResolvedSize resolvedSize_;
  Style style_;
  LayoutResults layout_;
};

inline Node* resolveRef(const YGNodeRef ref) {
  return static_cast<Node*>(ref);
}

inline const Node* resolveRef(const YGNodeConstRef ref) {
  return static_cast<const Node*>(ref);
}

} // namespace facebook::yoga
