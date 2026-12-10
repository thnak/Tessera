/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <algorithm>
#include <cstddef>
#include <iostream>

#include <yoga/algorithm/FlexDirection.h>
#include <yoga/debug/AssertFatal.h>
#include <yoga/debug/Log.h>
#include <yoga/node/Node.h>
#include <yoga/numeric/Comparison.h>

namespace facebook::yoga {

Node::Node() : Node{&Config::getDefault()} {}

Node::Node(const yoga::Config* config) {
  yoga::assertFatal(
      detail::claimNodeSlot(this),
      "A yoga::Node must be created with new: its groups live in the node arena");
  constructColdGroups();
  ctx().config = config;
  yoga::assertFatal(
      config != nullptr, "Attempting to construct Node with null config");

  if (config->useWebDefaults()) {
    useWebDefaults();
  }
}

// What a copy carries is what the compiler-generated copy carried: every role by value (children and
// owner too; the lazy measurement block is deep-copied).
Node::Node(const Node& node) : hot_(node.hot_) {
  yoga::assertFatal(
      detail::claimNodeSlot(this),
      "A yoga::Node must be created with new: its groups live in the node arena");
  copyColdGroupsFrom(node);
}

Node::Node(Node&& node) noexcept : hot_(std::move(node.hot_)) {
  yoga::assertFatal(
      detail::claimNodeSlot(this),
      "A yoga::Node must be created with new: its groups live in the node arena");
  moveColdGroupsFrom(node);
  for (auto c : links().children) {
    c->setOwner(this);
  }
}

Node::~Node() {
  destroyColdGroups();
}

// Groups 0 (hot_) is a member; 1 to 6 are placement-constructed at their fixed distances. Every
// group is written in full, so a slot a dead node left behind carries nothing into the next one.
void Node::constructColdGroups() {
  new (&nodeGroup<NodeFlexGroup>(this)) NodeFlexGroup{};
  new (&nodeGroup<NodeEdgesGroup>(this)) NodeEdgesGroup{};
  new (&nodeGroup<NodeRareGroup>(this)) NodeRareGroup{};
  new (&nodeGroup<NodeBoxGroup>(this)) NodeBoxGroup{};
  new (&nodeGroup<NodeCacheGroup>(this)) NodeCacheGroup{};
  new (&nodeGroup<NodeConfigGroup>(this)) NodeConfigGroup{};
}

void Node::copyColdGroupsFrom(const Node& other) {
  auto* from = const_cast<Node*>(&other);
  new (&nodeGroup<NodeFlexGroup>(this)) NodeFlexGroup(nodeGroup<NodeFlexGroup>(from));
  new (&nodeGroup<NodeEdgesGroup>(this)) NodeEdgesGroup(nodeGroup<NodeEdgesGroup>(from));
  new (&nodeGroup<NodeRareGroup>(this)) NodeRareGroup(nodeGroup<NodeRareGroup>(from));
  new (&nodeGroup<NodeBoxGroup>(this)) NodeBoxGroup(nodeGroup<NodeBoxGroup>(from));
  new (&nodeGroup<NodeCacheGroup>(this)) NodeCacheGroup(nodeGroup<NodeCacheGroup>(from));
  new (&nodeGroup<NodeConfigGroup>(this)) NodeConfigGroup(nodeGroup<NodeConfigGroup>(from));
}

void Node::moveColdGroupsFrom(Node& other) noexcept {
  new (&nodeGroup<NodeFlexGroup>(this)) NodeFlexGroup(std::move(nodeGroup<NodeFlexGroup>(&other)));
  new (&nodeGroup<NodeEdgesGroup>(this)) NodeEdgesGroup(std::move(nodeGroup<NodeEdgesGroup>(&other)));
  new (&nodeGroup<NodeRareGroup>(this)) NodeRareGroup(std::move(nodeGroup<NodeRareGroup>(&other)));
  new (&nodeGroup<NodeBoxGroup>(this)) NodeBoxGroup(std::move(nodeGroup<NodeBoxGroup>(&other)));
  new (&nodeGroup<NodeCacheGroup>(this)) NodeCacheGroup(std::move(nodeGroup<NodeCacheGroup>(&other)));
  new (&nodeGroup<NodeConfigGroup>(this)) NodeConfigGroup(std::move(nodeGroup<NodeConfigGroup>(&other)));
}

void Node::destroyColdGroups() noexcept {
  // Only the groups that own memory have a destructor to run (the measurement block, the value pool).
  nodeGroup<NodeRareGroup>(this).~NodeRareGroup();
  nodeGroup<NodeConfigGroup>(this).~NodeConfigGroup();
}

YGSize Node::measure(
    float availableWidth,
    MeasureMode widthMode,
    float availableHeight,
    MeasureMode heightMode) {
  const auto size = callbacks().measureFunc(
      this,
      availableWidth,
      unscopedEnum(widthMode),
      availableHeight,
      unscopedEnum(heightMode));

  if (yoga::isUndefined(size.height) || size.height < 0 ||
      yoga::isUndefined(size.width) || size.width < 0) {
    yoga::log(
        this,
        LogLevel::Warn,
        "Measure function returned an invalid dimension to Yoga: [width=%f, height=%f]",
        size.width,
        size.height);
    return {
        .width = maxOrDefined(0.0f, size.width),
        .height = maxOrDefined(0.0f, size.height)};
  }

  return size;
}

float Node::baseline(float width, float height) const {
  return callbacks().baselineFunc(this, width, height);
}

float Node::dimensionWithMargin(
    const FlexDirection axis,
    const float widthSize) {
  return getLayout().measuredDimension(dimension(axis)) +
      style().computeMarginForAxis(axis, widthSize);
}

bool Node::isLayoutDimensionDefined(const FlexDirection axis) {
  const float value = getLayout().measuredDimension(dimension(axis));
  return yoga::isDefined(value) && value >= 0.0f;
}

// Setters

void Node::setMeasureFunc(YGMeasureFunc measureFunc) {
  if (measureFunc == nullptr) {
    // TODO: t18095186 Move nodeType to opt-in function and mark appropriate
    // places in Litho
    setNodeType(NodeType::Default);
  } else {
    yoga::assertFatalWithNode(
        this,
        links().children.empty(),
        "Cannot set measure function: Nodes with measure functions cannot have "
        "children.");
    // TODO: t18095186 Move nodeType to opt-in function and mark appropriate
    // places in Litho
    setNodeType(NodeType::Text);
  }

  callbacks().measureFunc = measureFunc;
}

void Node::replaceChild(Node* child, size_t index) {
  auto previousChild = links().children[index];
  if (previousChild->style().display() == Display::Contents &&
      child->style().display() != Display::Contents) {
    ctx().contentsChildrenCount--;
  } else if (
      previousChild->style().display() != Display::Contents &&
      child->style().display() == Display::Contents) {
    ctx().contentsChildrenCount++;
  }

  links().children[index] = child;
}

void Node::replaceChild(Node* oldChild, Node* newChild) {
  if (oldChild->style().display() == Display::Contents &&
      newChild->style().display() != Display::Contents) {
    ctx().contentsChildrenCount--;
  } else if (
      oldChild->style().display() != Display::Contents &&
      newChild->style().display() == Display::Contents) {
    ctx().contentsChildrenCount++;
  }

  std::replace(links().children.begin(), links().children.end(), oldChild, newChild);
}

void Node::insertChild(Node* child, size_t index) {
  if (child->style().display() == Display::Contents) {
    ctx().contentsChildrenCount++;
  }

  links().children.insert(links().children.begin() + static_cast<ptrdiff_t>(index), child);
}

void Node::setConfig(yoga::Config* config) {
  yoga::assertFatal(
      config != nullptr, "Attempting to set a null config on a Node");
  yoga::assertFatalWithConfig(
      config,
      config->useWebDefaults() == ctx().config->useWebDefaults(),
      "UseWebDefaults may not be changed after constructing a Node");

  if (yoga::configUpdateInvalidatesLayout(*ctx().config, *config)) {
    markDirtyAndPropagate();
    getLayout().setConfigVersion(0);
  } else {
    // If the config is functionally the same, then align the configVersion so
    // that we can reuse the layout cache
    getLayout().setConfigVersion(config->getVersion());
  }

  ctx().config = config;
}

void Node::setDirty(bool isDirty) {
  if (static_cast<int>(isDirty) == dirtyState().isDirty) {
    return;
  }
  dirtyState().isDirty = isDirty;
  if (isDirty) {
    dirtyState().noAbsoluteBelow = false;
  } else {
    // Tessera patch (fourteenth): a clean node has nothing pending.
    dirtyState().styleChanged = false;
    dirtyState().childListChanged = false;
  }
  if (isDirty && (callbacks().dirtiedFunc != nullptr)) {
    callbacks().dirtiedFunc(this);
  }
}

bool Node::removeChild(Node* child) {
  auto p = std::find(links().children.begin(), links().children.end(), child);
  if (p != links().children.end()) {
    if (child->style().display() == Display::Contents) {
      ctx().contentsChildrenCount--;
    }

    links().children.erase(p);
    return true;
  }
  return false;
}

void Node::removeChild(size_t index) {
  if (links().children[index]->style().display() == Display::Contents) {
    ctx().contentsChildrenCount--;
  }

  links().children.erase(links().children.begin() + static_cast<ptrdiff_t>(index));
}

void Node::setLayoutDirection(Direction direction) {
  getLayout().setDirection(direction);
}

void Node::setLayoutMargin(float margin, PhysicalEdge edge) {
  getLayout().setMargin(edge, margin);
}

void Node::setLayoutBorder(float border, PhysicalEdge edge) {
  getLayout().setBorder(edge, border);
}

void Node::setLayoutPadding(float padding, PhysicalEdge edge) {
  getLayout().setPadding(edge, padding);
}

void Node::setLayoutLastOwnerDirection(Direction direction) {
  getLayout().setLastOwnerDirection(direction);
}

void Node::setLayoutComputedFlexBasis(const FloatOptional computedFlexBasis) {
  getLayout().setComputedFlexBasis(computedFlexBasis);
}

void Node::setLayoutPosition(float position, PhysicalEdge edge) {
  getLayout().setPosition(edge, position);
}

void Node::setLayoutComputedFlexBasisGeneration(
    uint32_t computedFlexBasisGeneration) {
  getLayout().setComputedFlexBasisGeneration(computedFlexBasisGeneration);
}

void Node::setLayoutMeasuredDimension(
    float measuredDimension,
    Dimension dimension) {
  getLayout().setMeasuredDimension(dimension, measuredDimension);
}

void Node::setLayoutHadOverflow(bool hadOverflow) {
  getLayout().setHadOverflow(hadOverflow);
}

void Node::setLayoutDimension(float LengthValue, Dimension dimension) {
  getLayout().setDimension(dimension, LengthValue);
}

// If both left and right are defined, then use left. Otherwise return +left or
// -right depending on which is defined. Ignore statically positioned nodes as
// insets do not apply to them.
float Node::relativePosition(
    FlexDirection axis,
    Direction direction,
    float axisSize) const {
  if (style().positionType() == PositionType::Static) {
    return 0;
  }
  if (style().isInlineStartPositionDefined(axis, direction) &&
      !style().isInlineStartPositionAuto(axis, direction)) {
    return style().computeInlineStartPosition(axis, direction, axisSize);
  }

  return -1 * style().computeInlineEndPosition(axis, direction, axisSize);
}

void Node::setPosition(
    const Direction direction,
    const float ownerWidth,
    const float ownerHeight) {
  /* Root nodes should be always layouted as LTR, so we don't return negative
   * values. */
  const Direction directionRespectingRoot =
      links().owner != nullptr ? direction : Direction::LTR;
  const FlexDirection mainAxis =
      yoga::resolveDirection(style().flexDirection(), directionRespectingRoot);
  const FlexDirection crossAxis =
      yoga::resolveCrossDirection(mainAxis, directionRespectingRoot);

  // In the case of position static these are just 0. See:
  // https://www.w3.org/TR/css-position-3/#valdef-position-static
  const float relativePositionMain = relativePosition(
      mainAxis,
      directionRespectingRoot,
      isRow(mainAxis) ? ownerWidth : ownerHeight);
  const float relativePositionCross = relativePosition(
      crossAxis,
      directionRespectingRoot,
      isRow(mainAxis) ? ownerHeight : ownerWidth);

  const auto mainAxisLeadingEdge = inlineStartEdge(mainAxis, direction);
  const auto mainAxisTrailingEdge = inlineEndEdge(mainAxis, direction);
  const auto crossAxisLeadingEdge = inlineStartEdge(crossAxis, direction);
  const auto crossAxisTrailingEdge = inlineEndEdge(crossAxis, direction);

  setLayoutPosition(
      (style().computeInlineStartMargin(mainAxis, direction, ownerWidth) +
       relativePositionMain),
      mainAxisLeadingEdge);
  setLayoutPosition(
      (style().computeInlineEndMargin(mainAxis, direction, ownerWidth) +
       relativePositionMain),
      mainAxisTrailingEdge);
  setLayoutPosition(
      (style().computeInlineStartMargin(crossAxis, direction, ownerWidth) +
       relativePositionCross),
      crossAxisLeadingEdge);
  setLayoutPosition(
      (style().computeInlineEndMargin(crossAxis, direction, ownerWidth) +
       relativePositionCross),
      crossAxisTrailingEdge);
}

Style::Length Node::processFlexBasis() const {
  Style::Length flexBasis = style().flexBasis();
  if (flexBasis.unit() != Unit::Auto && flexBasis.unit() != Unit::Undefined) {
    return flexBasis;
  }
  if (style().flex().isDefined() && style().flex().unwrap() > 0.0f) {
    return ctx().config->useWebDefaults() ? StyleLength::ofAuto()
                                     : StyleLength::points(0);
  }
  return StyleLength::ofAuto();
}

FloatOptional Node::resolveFlexBasis(
    Direction direction,
    FlexDirection flexDirection,
    float referenceLength,
    float ownerWidth) const {
  FloatOptional value = processFlexBasis().resolve(referenceLength);
  if (style().boxSizing() == BoxSizing::BorderBox) {
    return value;
  }

  Dimension dim = dimension(flexDirection);
  FloatOptional dimensionPaddingAndBorder = FloatOptional{
      style().computePaddingAndBorderForDimension(direction, dim, ownerWidth)};

  return value +
      (dimensionPaddingAndBorder.isDefined() ? dimensionPaddingAndBorder
                                             : FloatOptional{0.0});
}

void Node::processDimensions() {
  for (auto dim : {Dimension::Width, Dimension::Height}) {
    if (style().maxDimension(dim).isDefined() &&
        yoga::inexactEquals(
            style().maxDimension(dim), style().minDimension(dim))) {
      resolvedSize().dimensions[yoga::to_underlying(dim)] = style().maxDimension(dim);
    } else {
      resolvedSize().dimensions[yoga::to_underlying(dim)] = style().dimension(dim);
    }
  }
}

Direction Node::resolveDirection(const Direction ownerDirection) {
  if (style().direction() == Direction::Inherit) {
    return ownerDirection != Direction::Inherit ? ownerDirection
                                                : Direction::LTR;
  } else {
    return style().direction();
  }
}

void Node::clearChildren() {
  links().children.clear();
  links().children.shrink_to_fit();
}

// Other Methods

void Node::cloneChildrenIfNeeded() {
  size_t i = 0;
  for (Node*& child : links().children) {
    if (child->getOwner() != this) {
      child = resolveRef(ctx().config->cloneNode(child, this, i));
      child->setOwner(this);
    }
    i += 1;
  }
}

void Node::markDirtyAndPropagate() {
  dirtyState().styleChanged = true;
  propagateDirty();
}

void Node::markChildListChangedAndPropagate() {
  dirtyState().childListChanged = true;
  propagateDirty();
}

// An owner is dirty because a descendant is, which sets neither of its own reasons.
void Node::propagateDirty() {
  if (!dirtyState().isDirty) {
    setDirty(true);
    setLayoutComputedFlexBasis(FloatOptional());
    if (links().owner != nullptr) {
      links().owner->propagateDirty();
    }
  }
}

float Node::resolveFlexGrow() const {
  // Root nodes flexGrow should always be 0
  if (links().owner == nullptr) {
    return 0.0;
  }
  if (style().flexGrow().isDefined()) {
    return style().flexGrow().unwrap();
  }
  if (style().flex().isDefined() && style().flex().unwrap() > 0.0f) {
    return style().flex().unwrap();
  }
  return Style::DefaultFlexGrow;
}

float Node::resolveFlexShrink() const {
  if (links().owner == nullptr) {
    return 0.0;
  }
  if (style().flexShrink().isDefined()) {
    return style().flexShrink().unwrap();
  }
  if (!ctx().config->useWebDefaults() && style().flex().isDefined() &&
      style().flex().unwrap() < 0.0f) {
    return -style().flex().unwrap();
  }
  return ctx().config->useWebDefaults() ? Style::WebDefaultFlexShrink
                                   : Style::DefaultFlexShrink;
}

bool Node::isNodeFlexible() {
  return (
      (style().positionType() != PositionType::Absolute) &&
      (resolveFlexGrow() != 0 || resolveFlexShrink() != 0));
}

void Node::reset() {
  yoga::assertFatalWithNode(
      this,
      links().children.empty(),
      "Cannot reset a node which still has children attached");
  yoga::assertFatalWithNode(
      this, links().owner == nullptr, "Cannot reset a node still attached to a owner");

  const Config* config = getConfig();
  hot_ = NodeHotGroup{};
  destroyColdGroups();
  constructColdGroups();
  ctx().config = config;
  if (config->useWebDefaults()) {
    useWebDefaults();
  }
}

} // namespace facebook::yoga
