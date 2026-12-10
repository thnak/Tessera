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
    return context_;
  }

  bool alwaysFormsContainingBlock() const {
    return alwaysFormsContainingBlock_;
  }

  bool getHasNewLayout() const {
    return hasNewLayout_;
  }

  NodeType getNodeType() const {
    return nodeType_;
  }

  bool hasMeasureFunc() const noexcept {
    return measureFunc_ != nullptr;
  }

  YGSize measure(
      float availableWidth,
      MeasureMode widthMode,
      float availableHeight,
      MeasureMode heightMode);

  bool hasBaselineFunc() const noexcept {
    return baselineFunc_ != nullptr;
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
    return config_->hasErrata(errata);
  }

  YGDirtiedFunc getDirtiedFunc() const {
    return dirtiedFunc_;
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
    return lineIndex_;
  }

  bool isReferenceBaseline() const {
    return isReferenceBaseline_;
  }

  // returns the Node that owns this Node. An owner is used to identify
  // the YogaTree that a Node belongs to. This method will return the parent
  // of the Node when a Node only belongs to one YogaTree or nullptr when
  // the Node is shared between two or more YogaTrees.
  Node* getOwner() const {
    return owner_;
  }

  const std::vector<Node*>& getChildren() const {
    return children_;
  }

  Node* getChild(size_t index) const {
    return children_.at(index);
  }

  size_t getChildCount() const {
    return children_.size();
  }

  LayoutableChildren getLayoutChildren() const {
    return LayoutableChildren(this);
  }

  size_t getLayoutChildCount() const {
    if (contentsChildrenCount_ == 0) {
      return children_.size();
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
    return config_;
  }

  bool isDirty() const {
    return isDirty_;
  }

  Style::Length getProcessedDimension(Dimension dimension) const {
    return processedDimensions_[static_cast<size_t>(dimension)];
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
    context_ = context;
  }

  void setAlwaysFormsContainingBlock(bool alwaysFormsContainingBlock) {
    alwaysFormsContainingBlock_ = alwaysFormsContainingBlock;
  }

  void setHasNewLayout(bool hasNewLayout) {
    hasNewLayout_ = hasNewLayout;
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
    return descendantTouched_;
  }
  void clearDescendantTouched() {
    descendantTouched_ = false;
  }
  void markOwnersTouched() {
    for (Node* up = owner_; up != nullptr && !up->descendantTouched_; up = up->owner_) {
      up->descendantTouched_ = true;
    }
  }

  void setNodeType(NodeType nodeType) {
    nodeType_ = nodeType;
  }

  void setMeasureFunc(YGMeasureFunc measureFunc);

  void setBaselineFunc(YGBaselineFunc baseLineFunc) {
    baselineFunc_ = baseLineFunc;
  }

  void setDirtiedFunc(YGDirtiedFunc dirtiedFunc) {
    dirtiedFunc_ = dirtiedFunc;
  }

  void setStyle(const Style& style) {
    noteDisplayChange(style_.display(), style.display());
    style_ = style;
  }

  // Tessera patch (thirteenth): the owner's display:contents count must follow a child whose
  // display changes in place (it was only maintained when a child was inserted or removed), so the
  // count can stand in for reading every child's display. Called after the new display is known.
  void noteDisplayChange(Display before, Display after) {
    if (owner_ != nullptr && (before == Display::Contents) != (after == Display::Contents)) {
      if (after == Display::Contents) {
        owner_->contentsChildrenCount_++;
      } else {
        owner_->contentsChildrenCount_--;
      }
    }
  }

  uint32_t getContentsChildrenCount() const {
    return contentsChildrenCount_;
  }

  void setLayout(const LayoutResults& layout) {
    layout_ = layout;
  }

  void setLineIndex(size_t lineIndex) {
    lineIndex_ = static_cast<uint32_t>(lineIndex);
  }

  void setIsReferenceBaseline(bool isReferenceBaseline) {
    isReferenceBaseline_ = isReferenceBaseline;
  }

  void setOwner(Node* owner) {
    owner_ = owner;
  }

  void setChildren(const std::vector<Node*>& children) {
    children_ = children;
  }

  // Tessera patch (YGNodeSpliceChildren): replaces the child list with `count` nodes, reusing the
  // vector's capacity, and corrects the display:contents count by the nodes that left and joined
  // (the caller counted them, so the surviving children are never read).
  void spliceChildren(
      Node* const* children,
      size_t count,
      uint32_t contentsDropped,
      uint32_t contentsAdded) {
    children_.assign(children, children + count);
    contentsChildrenCount_ = contentsChildrenCount_ - contentsDropped + contentsAdded;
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
    return noAbsoluteBelow_;
  }
  void setNoAbsoluteBelow(bool value) {
    noAbsoluteBelow_ = value;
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
  // Own style, config or forced mark changed (sets `styleChanged_`).
  void markDirtyAndPropagate();
  // The child list changed (sets `childListChanged_`).
  void markChildListChangedAndPropagate();
  // Tessera patch (fourteenth): see CleanChildren.h.
  bool styleChanged() const {
    return styleChanged_;
  }
  bool childListChanged() const {
    return childListChanged_;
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

  bool hasNewLayout_ : 1 = true;
  bool isReferenceBaseline_ : 1 = false;
  bool isDirty_ : 1 = true;
  bool alwaysFormsContainingBlock_ : 1 = false;
  bool noAbsoluteBelow_ : 1 = false;
  bool descendantTouched_ : 1 = true;
  // Tessera patch (fourteenth): why the node is dirty. `styleChanged_`: its own style, config, or a
  // forced mark (what a flex item's owner reads about it); `childListChanged_`: a child was
  // inserted, removed or replaced. A node dirty only because a descendant changed has both clear.
  // Both are cleared when the node is laid out clean, and a new node starts with both set.
  bool styleChanged_ : 1 = true;
  bool childListChanged_ : 1 = true;
  NodeType nodeType_ : bitCount<NodeType>() = NodeType::Default;
  // Local patch: 32-bit (were size_t) and placed in the bitfield word's padding, so the two cost
  // no bytes of their own beyond one more 4-byte slot at the tail. A flex line index or a count of
  // display:contents children does not need 64 bits.
  uint32_t lineIndex_ = 0;
  void* context_ = nullptr;
  YGMeasureFunc measureFunc_ = nullptr;
  YGBaselineFunc baselineFunc_ = nullptr;
  YGDirtiedFunc dirtiedFunc_ = nullptr;
  Style style_;
  LayoutResults layout_;
  Node* owner_ = nullptr;
  std::vector<Node*> children_;
  const Config* config_;
  std::array<Style::Length, 2> processedDimensions_{
      {StyleLength::undefined(), StyleLength::undefined()}};
  uint32_t contentsChildrenCount_ = 0;
};

inline Node* resolveRef(const YGNodeRef ref) {
  return static_cast<Node*>(ref);
}

inline const Node* resolveRef(const YGNodeConstRef ref) {
  return static_cast<const Node*>(ref);
}

} // namespace facebook::yoga
