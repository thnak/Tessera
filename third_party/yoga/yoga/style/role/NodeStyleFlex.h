/*
 * Tessera local patch (sixteenth): NodeStyleFlex.
 *
 * One role of a yoga::Node: the flex-container and flex-item properties of the style: direction, wrap, alignment, display, box sizing and the flex shorthand handles. See third_party/yoga/PATCHES.md (patch 16) and
 * docs/design/node-cache-line-groups.md for the role table and who reads and writes it.
 */

#pragma once

#include <yoga/enums/Align.h>
#include <yoga/enums/BoxSizing.h>
#include <yoga/enums/Direction.h>
#include <yoga/enums/Display.h>
#include <yoga/enums/FlexDirection.h>
#include <yoga/enums/Justify.h>
#include <yoga/enums/Overflow.h>
#include <yoga/enums/PositionType.h>
#include <yoga/enums/Wrap.h>
#include <yoga/style/StyleValueHandle.h>

namespace facebook::yoga {

// Written by YGNodeStyleSet*; read for every node the flex loop visits. 12 bytes.
struct NodeStyleFlex {
  Direction direction : bitCount<Direction>() = Direction::Inherit;
  FlexDirection flexDirection : bitCount<FlexDirection>() = FlexDirection::Column;
  Justify justifyContent : bitCount<Justify>() = Justify::FlexStart;
  Align alignContent : bitCount<Align>() = Align::FlexStart;
  Align alignItems : bitCount<Align>() = Align::Stretch;
  Align alignSelf : bitCount<Align>() = Align::Auto;
  PositionType positionType : bitCount<PositionType>() = PositionType::Relative;
  Wrap flexWrap : bitCount<Wrap>() = Wrap::NoWrap;
  Overflow overflow : bitCount<Overflow>() = Overflow::Visible;
  Display display : bitCount<Display>() = Display::Flex;
  BoxSizing boxSizing : bitCount<BoxSizing>() = BoxSizing::BorderBox;

  StyleValueHandle flex{};
  StyleValueHandle flexGrow{};
  StyleValueHandle flexShrink{};
  StyleValueHandle flexBasis{StyleValueHandle::ofAuto()};
};

static_assert(sizeof(NodeStyleFlex) <= 64, "a node role must fit one cache line");

} // namespace facebook::yoga
