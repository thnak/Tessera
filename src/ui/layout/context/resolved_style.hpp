// SPDX-License-Identifier: MIT
//
// The resolved layout style of one node (ADR-143 sections 3.6 and 3.7): what the layout contexts
// read, derived once from the computed style by `style_resolve.cpp`. It is a Tessera value, not a
// copy of the old engine style; that mapping was deleted with the adapter (ADR-143 slice 7).

#pragma once

#include "length_types.hpp"

#include <cstdint>

namespace tessera::ui::layout::ctx {

enum class Position : std::uint8_t {
    Static,
    Relative, // a containing block for absolute descendants, laid out in flow
    Absolute,
    Fixed, // treated as Absolute (the old engine maps both to the same the old engine mode)
};

enum class Direction : std::uint8_t { Ltr, Rtl };

enum class FlexDirection : std::uint8_t { Row, RowReverse, Column, ColumnReverse };

enum class FlexWrap : std::uint8_t { NoWrap, Wrap, WrapReverse };

enum class Justify : std::uint8_t {
    FlexStart,
    Center,
    FlexEnd,
    SpaceBetween,
    SpaceAround,
    SpaceEvenly,
};

enum class Align : std::uint8_t {
    Auto,
    FlexStart,
    Center,
    FlexEnd,
    Stretch,
    Baseline,
    SpaceBetween,
    SpaceAround,
    SpaceEvenly,
};

enum class Overflow : std::uint8_t { Visible, Hidden, Scroll };

enum class BoxSizing : std::uint8_t { ContentBox, BorderBox };

// What a `display` value makes a node inside a table formatting context (ADR-143 slice 6): the
// table engine's classification, resolved with the style by `resolve_table_flags`. `None` and
// `Other` are both non-table boxes (the table engine turns them into anonymous cells); `Hidden`
// nodes are handled by the dispatcher before a table sees them.
enum class TablePart : std::uint8_t {
    None,
    Table, // table, inline-table
    Caption,
    ColumnGroup,
    Column,
    HeaderGroup,
    RowGroup,
    FooterGroup,
    Row,
    Cell,
    Other,
};

// The table keywords a node carries, packed into `LayoutNode::table_flags` (ADR-143 slice 6).
// Keeping them one byte leaves the node budget untouched.
namespace table_flags {
inline constexpr std::uint8_t kCollapse = 1;
inline constexpr std::uint8_t kFixedLayout = 2;
inline constexpr std::uint8_t kCaptionBottom = 4;
inline constexpr std::uint8_t kCellBaseline = 8;
} // namespace table_flags

// Four lengths in physical order left, top, right, bottom. Implicit float conversion on `Length`
// keeps `Edges{3.0f, 3.0f, 3.0f, 3.0f}` valid for point-only borders and tests.
struct Edges {
    Length left;
    Length top;
    Length right;
    Length bottom;
    friend constexpr bool operator==(const Edges&, const Edges&) = default;
};

struct ResolvedStyle {
    Position position = Position::Static;
    Direction direction = Direction::Ltr;
    FlexDirection flex_direction = FlexDirection::Row;
    FlexWrap flex_wrap = FlexWrap::NoWrap;
    Justify justify_content = Justify::FlexStart;
    Align align_items = Align::Stretch;
    Align align_content = Align::Stretch;
    Align align_self = Align::Auto;
    // Grid item and track alignment (ADR-143 slice 5). `justify-items`/`justify-self` have no flex
    // equivalent; `Auto` on `justify_self`/`align_self` inherits the container's `justify_items`/
    // `align_items`. `grid_justify_content` carries the same values as `Justify` but with grid's
    // `normal` initial value resolving to `Stretch` rather than `flex-start`.
    Align justify_items = Align::Stretch;
    Align justify_self = Align::Auto;
    Align grid_justify_content = Align::Stretch;
    // The UA stylesheet's internal `-tessera-inline` marker. The old engine maps it to `auto`; a
    // block parent then turns it into `flex-start` (block children do not stretch an inline-ish
    // box).
    bool inline_align_self = false;
    Overflow overflow = Overflow::Visible;
    // `auto` or `scroll` on either axis. Separate from `overflow`, which reads `hidden` on y first.
    bool scroll_container = false;
    BoxSizing box_sizing = BoxSizing::ContentBox;

    Length width;
    Length height;
    Length min_width;
    Length min_height;
    Length max_width;
    Length max_height;
    Length flex_basis;
    float flex_grow = 0.0f;
    // the old engine's default (web defaults off) is no shrinking; a computed style from the
    // cascade carries the registry's initial 1 and `number_property` reads it.
    float flex_shrink = 0.0f;
    // Zero: undefined. Positive: the CSS aspect ratio (a zero or infinite ratio is ignored).
    float aspect_ratio = 0.0f;

    Edges margin;
    Edges padding;
    Edges border;
    Length inset_left;
    Length inset_top;
    Length inset_right;
    Length inset_bottom;
    Length row_gap;
    Length column_gap;

    int order = 0;
    // `display: contents`: the node has no box of its own and its children join the parent's
    // formatting context (ADR-136).
    bool contents = false;
    // `container-type` size containment applied to an auto axis under `content-box` (issue #700);
    // the block and flex-column fill rules may undo it for a stretched child.
    bool contains_inline_auto = false;
    bool contains_block_auto = false;
    // `field-sizing: content`: an empty editable field is a measured leaf.
    bool sizes_to_content = false;

    friend bool operator==(const ResolvedStyle&, const ResolvedStyle&) = default;
};

} // namespace tessera::ui::layout::ctx
