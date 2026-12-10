/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <array>
#include <cstdint>
#include <type_traits>

#include <yoga/Yoga.h>

#include <yoga/algorithm/FlexDirection.h>
#include <yoga/enums/Align.h>
#include <yoga/enums/BoxSizing.h>
#include <yoga/enums/Dimension.h>
#include <yoga/enums/Direction.h>
#include <yoga/enums/Display.h>
#include <yoga/enums/Edge.h>
#include <yoga/enums/FlexDirection.h>
#include <yoga/enums/Gutter.h>
#include <yoga/enums/Justify.h>
#include <yoga/enums/Overflow.h>
#include <yoga/enums/PhysicalEdge.h>
#include <yoga/enums/PositionType.h>
#include <yoga/enums/Unit.h>
#include <yoga/enums/Wrap.h>
#include <yoga/numeric/FloatOptional.h>
#include <yoga/style/StyleLength.h>
#include <yoga/style/StyleValuePool.h>
#include <yoga/node/NodeGroups.h>
#include <yoga/style/role/NodeStyleBox.h>
#include <yoga/style/role/NodeStyleFlex.h>
#include <yoga/style/role/NodeStyleInsets.h>
#include <yoga/style/role/NodeStyleSize.h>

namespace facebook::yoga {

class YG_EXPORT Style {
 public:
  // The style of the node whose group 0 is at `hot`.
  explicit Style(void* hot) : hot_(hot) {}

  void copyFrom(const Style& other) {
    rFlex() = other.rFlex();
    rSize() = other.rSize();
    rBox() = other.rBox();
    rInsets() = other.rInsets();
    rPool() = other.rPool();
  }

  using Length = StyleLength;

  static constexpr float DefaultFlexGrow = 0.0f;
  static constexpr float DefaultFlexShrink = 0.0f;
  static constexpr float WebDefaultFlexShrink = 1.0f;

  Direction direction() const {
    return rFlex().direction;
  }
  void setDirection(Direction value) {
    rFlex().direction = value;
  }

  FlexDirection flexDirection() const {
    return rFlex().flexDirection;
  }
  void setFlexDirection(FlexDirection value) {
    rFlex().flexDirection = value;
  }

  Justify justifyContent() const {
    return rFlex().justifyContent;
  }
  void setJustifyContent(Justify value) {
    rFlex().justifyContent = value;
  }

  Align alignContent() const {
    return rFlex().alignContent;
  }
  void setAlignContent(Align value) {
    rFlex().alignContent = value;
  }

  Align alignItems() const {
    return rFlex().alignItems;
  }
  void setAlignItems(Align value) {
    rFlex().alignItems = value;
  }

  Align alignSelf() const {
    return rFlex().alignSelf;
  }
  void setAlignSelf(Align value) {
    rFlex().alignSelf = value;
  }

  PositionType positionType() const {
    return rFlex().positionType;
  }
  void setPositionType(PositionType value) {
    rFlex().positionType = value;
  }

  Wrap flexWrap() const {
    return rFlex().flexWrap;
  }
  void setFlexWrap(Wrap value) {
    rFlex().flexWrap = value;
  }

  Overflow overflow() const {
    return rFlex().overflow;
  }
  void setOverflow(Overflow value) {
    rFlex().overflow = value;
  }

  Display display() const {
    return rFlex().display;
  }
  void setDisplay(Display value) {
    rFlex().display = value;
  }

  FloatOptional flex() const {
    return rPool().getNumber(rFlex().flex);
  }
  void setFlex(FloatOptional value) {
    rPool().store(rFlex().flex, value);
  }

  FloatOptional flexGrow() const {
    return rPool().getNumber(rFlex().flexGrow);
  }
  void setFlexGrow(FloatOptional value) {
    rPool().store(rFlex().flexGrow, value);
  }

  FloatOptional flexShrink() const {
    return rPool().getNumber(rFlex().flexShrink);
  }
  void setFlexShrink(FloatOptional value) {
    rPool().store(rFlex().flexShrink, value);
  }

  Style::Length flexBasis() const {
    return rPool().getLength(rFlex().flexBasis);
  }
  void setFlexBasis(Style::Length value) {
    rPool().store(rFlex().flexBasis, value);
  }

  Style::Length margin(Edge edge) const {
    return rPool().getLength(rBox().margin[yoga::to_underlying(edge)]);
  }
  void setMargin(Edge edge, Style::Length value) {
    rPool().store(rBox().margin[yoga::to_underlying(edge)], value);
  }

  Style::Length position(Edge edge) const {
    return rPool().getLength(rInsets().position[yoga::to_underlying(edge)]);
  }
  void setPosition(Edge edge, Style::Length value) {
    rPool().store(rInsets().position[yoga::to_underlying(edge)], value);
  }

  Style::Length padding(Edge edge) const {
    return rPool().getLength(rBox().padding[yoga::to_underlying(edge)]);
  }
  void setPadding(Edge edge, Style::Length value) {
    rPool().store(rBox().padding[yoga::to_underlying(edge)], value);
  }

  Style::Length border(Edge edge) const {
    return rPool().getLength(rBox().border[yoga::to_underlying(edge)]);
  }
  void setBorder(Edge edge, Style::Length value) {
    rPool().store(rBox().border[yoga::to_underlying(edge)], value);
  }

  Style::Length gap(Gutter gutter) const {
    return rPool().getLength(rInsets().gap[yoga::to_underlying(gutter)]);
  }
  void setGap(Gutter gutter, Style::Length value) {
    rPool().store(rInsets().gap[yoga::to_underlying(gutter)], value);
  }

  Style::Length dimension(Dimension axis) const {
    return rPool().getLength(rSize().dimensions[yoga::to_underlying(axis)]);
  }
  void setDimension(Dimension axis, Style::Length value) {
    rPool().store(rSize().dimensions[yoga::to_underlying(axis)], value);
  }

  Style::Length minDimension(Dimension axis) const {
    return rPool().getLength(rSize().minDimensions[yoga::to_underlying(axis)]);
  }
  void setMinDimension(Dimension axis, Style::Length value) {
    rPool().store(rSize().minDimensions[yoga::to_underlying(axis)], value);
  }

  FloatOptional resolvedMinDimension(
      Direction direction,
      Dimension axis,
      float referenceLength,
      float ownerWidth) const {
    FloatOptional value = minDimension(axis).resolve(referenceLength);
    // An undefined limit stays undefined whatever padding and border are added (NaN + x), so the
    // edge walk is only for a node that sets one: most nodes set no min or max.
    if (!value.isDefined()) {
      return value;
    }
    if (boxSizing() == BoxSizing::BorderBox) {
      return value;
    }

    FloatOptional dimensionPaddingAndBorder = FloatOptional{
        computePaddingAndBorderForDimension(direction, axis, ownerWidth)};

    return value +
        (dimensionPaddingAndBorder.isDefined() ? dimensionPaddingAndBorder
                                               : FloatOptional{0.0});
  }

  Style::Length maxDimension(Dimension axis) const {
    return rPool().getLength(rSize().maxDimensions[yoga::to_underlying(axis)]);
  }
  void setMaxDimension(Dimension axis, Style::Length value) {
    rPool().store(rSize().maxDimensions[yoga::to_underlying(axis)], value);
  }

  FloatOptional resolvedMaxDimension(
      Direction direction,
      Dimension axis,
      float referenceLength,
      float ownerWidth) const {
    FloatOptional value = maxDimension(axis).resolve(referenceLength);
    // An undefined limit stays undefined whatever padding and border are added (NaN + x), so the
    // edge walk is only for a node that sets one: most nodes set no min or max.
    if (!value.isDefined()) {
      return value;
    }
    if (boxSizing() == BoxSizing::BorderBox) {
      return value;
    }

    FloatOptional dimensionPaddingAndBorder = FloatOptional{
        computePaddingAndBorderForDimension(direction, axis, ownerWidth)};

    return value +
        (dimensionPaddingAndBorder.isDefined() ? dimensionPaddingAndBorder
                                               : FloatOptional{0.0});
  }

  FloatOptional aspectRatio() const {
    return rPool().getNumber(rSize().aspectRatio);
  }
  void setAspectRatio(FloatOptional value) {
    // degenerate aspect ratios act as auto.
    // see https://drafts.csswg.org/css-sizing-4/#valdef-aspect-ratio-ratio
    rPool().store(
        rSize().aspectRatio,
        value == 0.0f || std::isinf(value.unwrap()) ? FloatOptional{} : value);
  }

  BoxSizing boxSizing() const {
    return rFlex().boxSizing;
  }
  void setBoxSizing(BoxSizing value) {
    rFlex().boxSizing = value;
  }

  bool horizontalInsetsDefined() const {
    return rInsets().position[yoga::to_underlying(Edge::Left)].isDefined() ||
        rInsets().position[yoga::to_underlying(Edge::Right)].isDefined() ||
        rInsets().position[yoga::to_underlying(Edge::All)].isDefined() ||
        rInsets().position[yoga::to_underlying(Edge::Horizontal)].isDefined() ||
        rInsets().position[yoga::to_underlying(Edge::Start)].isDefined() ||
        rInsets().position[yoga::to_underlying(Edge::End)].isDefined();
  }

  bool verticalInsetsDefined() const {
    return rInsets().position[yoga::to_underlying(Edge::Top)].isDefined() ||
        rInsets().position[yoga::to_underlying(Edge::Bottom)].isDefined() ||
        rInsets().position[yoga::to_underlying(Edge::All)].isDefined() ||
        rInsets().position[yoga::to_underlying(Edge::Vertical)].isDefined();
  }

  bool isFlexStartPositionDefined(FlexDirection axis, Direction direction)
      const {
    return computePosition(flexStartEdge(axis), direction).isDefined();
  }

  bool isFlexStartPositionAuto(FlexDirection axis, Direction direction) const {
    return computePosition(flexStartEdge(axis), direction).isAuto();
  }

  bool isInlineStartPositionDefined(FlexDirection axis, Direction direction)
      const {
    return computePosition(inlineStartEdge(axis, direction), direction)
        .isDefined();
  }

  bool isInlineStartPositionAuto(FlexDirection axis, Direction direction)
      const {
    return computePosition(inlineStartEdge(axis, direction), direction)
        .isAuto();
  }

  bool isFlexEndPositionDefined(FlexDirection axis, Direction direction) const {
    return computePosition(flexEndEdge(axis), direction).isDefined();
  }

  bool isFlexEndPositionAuto(FlexDirection axis, Direction direction) const {
    return computePosition(flexEndEdge(axis), direction).isAuto();
  }

  bool isInlineEndPositionDefined(FlexDirection axis, Direction direction)
      const {
    return computePosition(inlineEndEdge(axis, direction), direction)
        .isDefined();
  }

  bool isInlineEndPositionAuto(FlexDirection axis, Direction direction) const {
    return computePosition(inlineEndEdge(axis, direction), direction).isAuto();
  }

  float computeFlexStartPosition(
      FlexDirection axis,
      Direction direction,
      float axisSize) const {
    return computePosition(flexStartEdge(axis), direction)
        .resolve(axisSize)
        .unwrapOrDefault(0.0f);
  }

  float computeInlineStartPosition(
      FlexDirection axis,
      Direction direction,
      float axisSize) const {
    return computePosition(inlineStartEdge(axis, direction), direction)
        .resolve(axisSize)
        .unwrapOrDefault(0.0f);
  }

  float computeFlexEndPosition(
      FlexDirection axis,
      Direction direction,
      float axisSize) const {
    return computePosition(flexEndEdge(axis), direction)
        .resolve(axisSize)
        .unwrapOrDefault(0.0f);
  }

  float computeInlineEndPosition(
      FlexDirection axis,
      Direction direction,
      float axisSize) const {
    return computePosition(inlineEndEdge(axis, direction), direction)
        .resolve(axisSize)
        .unwrapOrDefault(0.0f);
  }

  float computeFlexStartMargin(
      FlexDirection axis,
      Direction direction,
      float widthSize) const {
    return computeMargin(flexStartEdge(axis), direction)
        .resolve(widthSize)
        .unwrapOrDefault(0.0f);
  }

  float computeInlineStartMargin(
      FlexDirection axis,
      Direction direction,
      float widthSize) const {
    return computeMargin(inlineStartEdge(axis, direction), direction)
        .resolve(widthSize)
        .unwrapOrDefault(0.0f);
  }

  float computeFlexEndMargin(
      FlexDirection axis,
      Direction direction,
      float widthSize) const {
    return computeMargin(flexEndEdge(axis), direction)
        .resolve(widthSize)
        .unwrapOrDefault(0.0f);
  }

  float computeInlineEndMargin(
      FlexDirection axis,
      Direction direction,
      float widthSize) const {
    return computeMargin(inlineEndEdge(axis, direction), direction)
        .resolve(widthSize)
        .unwrapOrDefault(0.0f);
  }

  float computeFlexStartBorder(FlexDirection axis, Direction direction) const {
    return maxOrDefined(
        computeBorder(flexStartEdge(axis), direction).resolve(0.0f).unwrap(),
        0.0f);
  }

  float computeInlineStartBorder(FlexDirection axis, Direction direction)
      const {
    return maxOrDefined(
        computeBorder(inlineStartEdge(axis, direction), direction)
            .resolve(0.0f)
            .unwrap(),
        0.0f);
  }

  float computeFlexEndBorder(FlexDirection axis, Direction direction) const {
    return maxOrDefined(
        computeBorder(flexEndEdge(axis), direction).resolve(0.0f).unwrap(),
        0.0f);
  }

  float computeInlineEndBorder(FlexDirection axis, Direction direction) const {
    return maxOrDefined(
        computeBorder(inlineEndEdge(axis, direction), direction)
            .resolve(0.0f)
            .unwrap(),
        0.0f);
  }

  float computeFlexStartPadding(
      FlexDirection axis,
      Direction direction,
      float widthSize) const {
    return maxOrDefined(
        computePadding(flexStartEdge(axis), direction)
            .resolve(widthSize)
            .unwrap(),
        0.0f);
  }

  float computeInlineStartPadding(
      FlexDirection axis,
      Direction direction,
      float widthSize) const {
    return maxOrDefined(
        computePadding(inlineStartEdge(axis, direction), direction)
            .resolve(widthSize)
            .unwrap(),
        0.0f);
  }

  float computeFlexEndPadding(
      FlexDirection axis,
      Direction direction,
      float widthSize) const {
    return maxOrDefined(
        computePadding(flexEndEdge(axis), direction)
            .resolve(widthSize)
            .unwrap(),
        0.0f);
  }

  float computeInlineEndPadding(
      FlexDirection axis,
      Direction direction,
      float widthSize) const {
    return maxOrDefined(
        computePadding(inlineEndEdge(axis, direction), direction)
            .resolve(widthSize)
            .unwrap(),
        0.0f);
  }

  float computeInlineStartPaddingAndBorder(
      FlexDirection axis,
      Direction direction,
      float widthSize) const {
    return computeInlineStartPadding(axis, direction, widthSize) +
        computeInlineStartBorder(axis, direction);
  }

  float computeFlexStartPaddingAndBorder(
      FlexDirection axis,
      Direction direction,
      float widthSize) const {
    return computeFlexStartPadding(axis, direction, widthSize) +
        computeFlexStartBorder(axis, direction);
  }

  float computeInlineEndPaddingAndBorder(
      FlexDirection axis,
      Direction direction,
      float widthSize) const {
    return computeInlineEndPadding(axis, direction, widthSize) +
        computeInlineEndBorder(axis, direction);
  }

  float computeFlexEndPaddingAndBorder(
      FlexDirection axis,
      Direction direction,
      float widthSize) const {
    return computeFlexEndPadding(axis, direction, widthSize) +
        computeFlexEndBorder(axis, direction);
  }

  float computePaddingAndBorderForDimension(
      Direction direction,
      Dimension dimension,
      float widthSize) const {
    FlexDirection flexDirectionForDimension = dimension == Dimension::Width
        ? FlexDirection::Row
        : FlexDirection::Column;

    return computeFlexStartPaddingAndBorder(
               flexDirectionForDimension, direction, widthSize) +
        computeFlexEndPaddingAndBorder(
               flexDirectionForDimension, direction, widthSize);
  }

  float computeBorderForAxis(FlexDirection axis) const {
    return computeInlineStartBorder(axis, Direction::LTR) +
        computeInlineEndBorder(axis, Direction::LTR);
  }

  float computeMarginForAxis(FlexDirection axis, float widthSize) const {
    // The total margin for a given axis does not depend on the direction
    // so hardcoding LTR here to avoid piping direction to this function
    return computeInlineStartMargin(axis, Direction::LTR, widthSize) +
        computeInlineEndMargin(axis, Direction::LTR, widthSize);
  }

  float computeGapForAxis(FlexDirection axis, float ownerSize) const {
    auto gap = isRow(axis) ? computeColumnGap() : computeRowGap();
    return maxOrDefined(gap.resolve(ownerSize).unwrap(), 0.0f);
  }

  bool flexStartMarginIsAuto(FlexDirection axis, Direction direction) const {
    return computeMargin(flexStartEdge(axis), direction).isAuto();
  }

  bool flexEndMarginIsAuto(FlexDirection axis, Direction direction) const {
    return computeMargin(flexEndEdge(axis), direction).isAuto();
  }

  bool operator==(const Style& other) const {
    return rFlex().direction == other.rFlex().direction &&
        rFlex().flexDirection == other.rFlex().flexDirection &&
        rFlex().justifyContent == other.rFlex().justifyContent &&
        rFlex().alignContent == other.rFlex().alignContent &&
        rFlex().alignItems == other.rFlex().alignItems && rFlex().alignSelf == other.rFlex().alignSelf &&
        rFlex().positionType == other.rFlex().positionType && rFlex().flexWrap == other.rFlex().flexWrap &&
        rFlex().overflow == other.rFlex().overflow && rFlex().display == other.rFlex().display &&
        numbersEqual(rFlex().flex, rPool(), other.rFlex().flex, other.rPool()) &&
        numbersEqual(rFlex().flexGrow, rPool(), other.rFlex().flexGrow, other.rPool()) &&
        numbersEqual(rFlex().flexShrink, rPool(), other.rFlex().flexShrink, other.rPool()) &&
        lengthsEqual(rFlex().flexBasis, rPool(), other.rFlex().flexBasis, other.rPool()) &&
        lengthsEqual(rBox().margin, rPool(), other.rBox().margin, other.rPool()) &&
        lengthsEqual(rInsets().position, rPool(), other.rInsets().position, other.rPool()) &&
        lengthsEqual(rBox().padding, rPool(), other.rBox().padding, other.rPool()) &&
        lengthsEqual(rBox().border, rPool(), other.rBox().border, other.rPool()) &&
        lengthsEqual(rInsets().gap, rPool(), other.rInsets().gap, other.rPool()) &&
        lengthsEqual(rSize().dimensions, rPool(), other.rSize().dimensions, other.rPool()) &&
        lengthsEqual(
               rSize().minDimensions, rPool(), other.rSize().minDimensions, other.rPool()) &&
        lengthsEqual(
               rSize().maxDimensions, rPool(), other.rSize().maxDimensions, other.rPool()) &&
        numbersEqual(rSize().aspectRatio, rPool(), other.rSize().aspectRatio, other.rPool());
  }

  bool operator!=(const Style& other) const {
    return !(*this == other);
  }

 private:
  using Dimensions = StyleDimensions;
  using Edges = StyleEdges;
  using Gutters = StyleGutters;

  static inline bool numbersEqual(
      const StyleValueHandle& lhsHandle,
      const StyleValuePool& lhsPool,
      const StyleValueHandle& rhsHandle,
      const StyleValuePool& rhsPool) {
    return (lhsHandle.isUndefined() && rhsHandle.isUndefined()) ||
        (lhsPool.getNumber(lhsHandle) == rhsPool.getNumber(rhsHandle));
  }

  static inline bool lengthsEqual(
      const StyleValueHandle& lhsHandle,
      const StyleValuePool& lhsPool,
      const StyleValueHandle& rhsHandle,
      const StyleValuePool& rhsPool) {
    return (lhsHandle.isUndefined() && rhsHandle.isUndefined()) ||
        (lhsPool.getLength(lhsHandle) == rhsPool.getLength(rhsHandle));
  }

  template <size_t N>
  static inline bool lengthsEqual(
      const std::array<StyleValueHandle, N>& lhs,
      const StyleValuePool& lhsPool,
      const std::array<StyleValueHandle, N>& rhs,
      const StyleValuePool& rhsPool) {
    return std::equal(
        lhs.begin(),
        lhs.end(),
        rhs.begin(),
        rhs.end(),
        [&](const auto& lhs, const auto& rhs) {
          return lengthsEqual(lhs, lhsPool, rhs, rhsPool);
        });
  }

  Style::Length computeColumnGap() const {
    if (rInsets().gap[yoga::to_underlying(Gutter::Column)].isDefined()) {
      return rPool().getLength(rInsets().gap[yoga::to_underlying(Gutter::Column)]);
    } else {
      return rPool().getLength(rInsets().gap[yoga::to_underlying(Gutter::All)]);
    }
  }

  Style::Length computeRowGap() const {
    if (rInsets().gap[yoga::to_underlying(Gutter::Row)].isDefined()) {
      return rPool().getLength(rInsets().gap[yoga::to_underlying(Gutter::Row)]);
    } else {
      return rPool().getLength(rInsets().gap[yoga::to_underlying(Gutter::All)]);
    }
  }

  Style::Length computeLeftEdge(const Edges& edges, Direction layoutDirection)
      const {
    if (layoutDirection == Direction::LTR &&
        edges[yoga::to_underlying(Edge::Start)].isDefined()) {
      return rPool().getLength(edges[yoga::to_underlying(Edge::Start)]);
    } else if (
        layoutDirection == Direction::RTL &&
        edges[yoga::to_underlying(Edge::End)].isDefined()) {
      return rPool().getLength(edges[yoga::to_underlying(Edge::End)]);
    } else if (edges[yoga::to_underlying(Edge::Left)].isDefined()) {
      return rPool().getLength(edges[yoga::to_underlying(Edge::Left)]);
    } else if (edges[yoga::to_underlying(Edge::Horizontal)].isDefined()) {
      return rPool().getLength(edges[yoga::to_underlying(Edge::Horizontal)]);
    } else {
      return rPool().getLength(edges[yoga::to_underlying(Edge::All)]);
    }
  }

  Style::Length computeTopEdge(const Edges& edges) const {
    if (edges[yoga::to_underlying(Edge::Top)].isDefined()) {
      return rPool().getLength(edges[yoga::to_underlying(Edge::Top)]);
    } else if (edges[yoga::to_underlying(Edge::Vertical)].isDefined()) {
      return rPool().getLength(edges[yoga::to_underlying(Edge::Vertical)]);
    } else {
      return rPool().getLength(edges[yoga::to_underlying(Edge::All)]);
    }
  }

  Style::Length computeRightEdge(const Edges& edges, Direction layoutDirection)
      const {
    if (layoutDirection == Direction::LTR &&
        edges[yoga::to_underlying(Edge::End)].isDefined()) {
      return rPool().getLength(edges[yoga::to_underlying(Edge::End)]);
    } else if (
        layoutDirection == Direction::RTL &&
        edges[yoga::to_underlying(Edge::Start)].isDefined()) {
      return rPool().getLength(edges[yoga::to_underlying(Edge::Start)]);
    } else if (edges[yoga::to_underlying(Edge::Right)].isDefined()) {
      return rPool().getLength(edges[yoga::to_underlying(Edge::Right)]);
    } else if (edges[yoga::to_underlying(Edge::Horizontal)].isDefined()) {
      return rPool().getLength(edges[yoga::to_underlying(Edge::Horizontal)]);
    } else {
      return rPool().getLength(edges[yoga::to_underlying(Edge::All)]);
    }
  }

  Style::Length computeBottomEdge(const Edges& edges) const {
    if (edges[yoga::to_underlying(Edge::Bottom)].isDefined()) {
      return rPool().getLength(edges[yoga::to_underlying(Edge::Bottom)]);
    } else if (edges[yoga::to_underlying(Edge::Vertical)].isDefined()) {
      return rPool().getLength(edges[yoga::to_underlying(Edge::Vertical)]);
    } else {
      return rPool().getLength(edges[yoga::to_underlying(Edge::All)]);
    }
  }

  Style::Length computePosition(PhysicalEdge edge, Direction direction) const {
    switch (edge) {
      case PhysicalEdge::Left:
        return computeLeftEdge(rInsets().position, direction);
      case PhysicalEdge::Top:
        return computeTopEdge(rInsets().position);
      case PhysicalEdge::Right:
        return computeRightEdge(rInsets().position, direction);
      case PhysicalEdge::Bottom:
        return computeBottomEdge(rInsets().position);
    }

    fatalWithMessage("Invalid physical edge");
  }

  Style::Length computeMargin(PhysicalEdge edge, Direction direction) const {
    switch (edge) {
      case PhysicalEdge::Left:
        return computeLeftEdge(rBox().margin, direction);
      case PhysicalEdge::Top:
        return computeTopEdge(rBox().margin);
      case PhysicalEdge::Right:
        return computeRightEdge(rBox().margin, direction);
      case PhysicalEdge::Bottom:
        return computeBottomEdge(rBox().margin);
    }

    fatalWithMessage("Invalid physical edge");
  }

  Style::Length computePadding(PhysicalEdge edge, Direction direction) const {
    switch (edge) {
      case PhysicalEdge::Left:
        return computeLeftEdge(rBox().padding, direction);
      case PhysicalEdge::Top:
        return computeTopEdge(rBox().padding);
      case PhysicalEdge::Right:
        return computeRightEdge(rBox().padding, direction);
      case PhysicalEdge::Bottom:
        return computeBottomEdge(rBox().padding);
    }

    fatalWithMessage("Invalid physical edge");
  }

  Style::Length computeBorder(PhysicalEdge edge, Direction direction) const {
    switch (edge) {
      case PhysicalEdge::Left:
        return computeLeftEdge(rBox().border, direction);
      case PhysicalEdge::Top:
        return computeTopEdge(rBox().border);
      case PhysicalEdge::Right:
        return computeRightEdge(rBox().border, direction);
      case PhysicalEdge::Bottom:
        return computeBottomEdge(rBox().border);
    }

    fatalWithMessage("Invalid physical edge");
  }

  // Role access (patch 16): a Style is a view of the five style roles of one node, which sit in
  // three of its cache-line groups (NodeGroups.h). Copying a Style copies the view, not the style;
  // setStyle / copyFrom copy the values.
  NodeStyleFlex& rFlex() const {
    return nodeGroup<NodeFlexGroup>(hot_).flex;
  }
  NodeStyleSize& rSize() const {
    return nodeGroup<NodeFlexGroup>(hot_).size;
  }
  NodeStyleBox& rBox() const {
    return nodeGroup<NodeEdgesGroup>(hot_).box;
  }
  NodeStyleInsets& rInsets() const {
    return nodeGroup<NodeRareGroup>(hot_).insets;
  }
  StyleValuePool& rPool() const {
    return nodeGroup<NodeConfigGroup>(hot_).pool;
  }

  void* hot_;
};

} // namespace facebook::yoga
