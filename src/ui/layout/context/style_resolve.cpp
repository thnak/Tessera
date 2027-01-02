// SPDX-License-Identifier: MIT
//
// ComputedStyle -> ctx::ResolvedStyle. Mirrors layout_style.cpp's mapping (and layout_block_fill's
// contents-host forwarding) so the formatting-context contexts reproduce the old engine's
// boxes byte for byte (ADR-143 section 6.2).

#include "context/style_resolve.hpp"
#include "context/style_resolve_internal.hpp"
#include "layout_length.hpp"
#include "layout_style.hpp"
#include "tessera/foundation/value/keyword.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string_view>

namespace tessera::ui::layout::ctx {

namespace {

using style::ComputedStyle;

using resolve_detail::apply_scrollbar_gutter;
using resolve_detail::border_physical;
using resolve_detail::collapse_edges;
using resolve_detail::declared_margin;
using resolve_detail::inline_border_width;
using resolve_detail::margin_edge_length;
using resolve_detail::PhysicalEdges;

// Ids, not names: read for every node under a `display: contents` host, where a name costs a
// case fold and a hash per read.
constexpr style::PropertyId kEdgeIds[6] = {
    style::PropertyId::MarginTop,         style::PropertyId::MarginRight,
    style::PropertyId::MarginBottom,      style::PropertyId::MarginLeft,
    style::PropertyId::MarginInlineStart, style::PropertyId::MarginInlineEnd};
constexpr style::PropertyRef kPaddingNames[6] = {"padding-top",          "padding-right",
                                                 "padding-bottom",       "padding-left",
                                                 "padding-inline-start", "padding-inline-end"};
constexpr style::PropertyRef kInsetNames[6] = {
    "top", "right", "bottom", "left", "inset-inline-start", "inset-inline-end"};

bool keyword_is(const style::ComputedStyle& computed, style::PropertyRef name,
                style::KeywordRef keyword) {
    return detail::read_keyword(computed, name).is(keyword);
}

bool is_auto_or_absent(const style::ComputedStyle& computed, style::PropertyId id) {
    if (!computed.effective_typed(id).has_value() && computed.find(id) == nullptr) {
        return true;
    }
    return detail::read_keyword(computed, id).is("auto");
}

Length from_typed(const std::optional<Length>& length) {
    return length ? *length : Length{};
}

int order_value_of(const ComputedStyle& computed) {
    float number = 0.0f;
    if (const auto typed = computed.effective_typed(style::PropertyId::Order)) {
        if (typed->tag == style::ValueTag::Number) {
            number = typed->as_float();
        } else if (typed->tag == style::ValueTag::Integer) {
            number = static_cast<float>(static_cast<std::int32_t>(typed->payload));
        } else {
            return 0;
        }
    } else {
        return 0;
    }
    if (number != std::floor(number) || number < -1.0e6f || number > 1.0e6f) {
        return 0;
    }
    return static_cast<int>(number);
}

Align align_from(const detail::KeywordRead& value) {
    if (value.is("flex-start") || value.is("start") || value.is("left")) {
        return Align::FlexStart;
    }
    if (value.is("center")) {
        return Align::Center;
    }
    if (value.is("flex-end") || value.is("end") || value.is("right")) {
        return Align::FlexEnd;
    }
    if (value.is("baseline")) {
        return Align::Baseline;
    }
    if (value.is("space-between")) {
        return Align::SpaceBetween;
    }
    if (value.is("space-around")) {
        return Align::SpaceAround;
    }
    if (value.is("space-evenly")) {
        return Align::SpaceEvenly;
    }
    return Align::Stretch;
}

Justify justify_from(const detail::KeywordRead& value) {
    if (value.is("center")) {
        return Justify::Center;
    }
    if (value.is("flex-end") || value.is("end") || value.is("right")) {
        return Justify::FlexEnd;
    }
    if (value.is("space-between")) {
        return Justify::SpaceBetween;
    }
    if (value.is("space-around")) {
        return Justify::SpaceAround;
    }
    if (value.is("space-evenly")) {
        return Justify::SpaceEvenly;
    }
    return Justify::FlexStart;
}

FlexDirection flex_direction_from(const detail::KeywordRead& value) {
    if (value.is("column")) {
        return FlexDirection::Column;
    }
    if (value.is("column-reverse")) {
        return FlexDirection::ColumnReverse;
    }
    if (value.is("row-reverse")) {
        return FlexDirection::RowReverse;
    }
    return FlexDirection::Row;
}

bool declared_factor(const ComputedStyle& computed, style::PropertyId id, float& out) {
    if (!computed.contains(id)) {
        return false;
    }
    const auto typed = computed.effective_typed(id);
    if (!typed) {
        return false;
    }
    if (typed->tag == style::ValueTag::Number) {
        out = typed->as_float();
        return true;
    }
    if (typed->tag == style::ValueTag::Integer) {
        out = static_cast<float>(static_cast<std::int32_t>(typed->payload));
        return true;
    }
    return false;
}
} // namespace

DisplayKind resolve_display(const ComputedStyle& computed) {
    const detail::KeywordRead display = detail::read_keyword(computed, style::PropertyId::Display);
    if (display.is("none")) {
        return DisplayKind::Hidden;
    }
    if (display.is("contents")) {
        return DisplayKind::Contents;
    }
    if (display.is("grid") || display.is("inline-grid")) {
        return DisplayKind::Grid;
    }
    // ADR-143 section 9 item 7: "grid lanes" is spelled as its own `display` value. The earlier
    // "masonry" spellings are not accepted; the style validator drops them with an
    // unsupported-value diagnostic before a computed style carries them here.
    if (display.is("grid-lanes")) {
        return DisplayKind::GridLanes;
    }
    if (display.is("table") || display.is("inline-table")) {
        return DisplayKind::Table;
    }
    if (display.is("block") || display.is("table-cell") || display.is("table-caption") ||
        display.is("list-item")) {
        return DisplayKind::Block;
    }
    return DisplayKind::Flex;
}

ContentsForwarding forward_contents(const ComputedStyle& computed,
                                    const LayoutViewport& element_viewport,
                                    const ContentsForwarding& inherited) {
    CalcScope calc;
    ContentsForwarding out = inherited;
    float grow = 0.0f;
    float shrink = 0.0f;
    if (declared_factor(computed, style::PropertyId::FlexGrow, grow)) {
        out.has_grow = true;
        out.grow = grow;
    }
    if (declared_factor(computed, style::PropertyId::FlexShrink, shrink)) {
        out.has_shrink = true;
        out.shrink = shrink;
    }
    for (std::size_t i = 0; i < 6; ++i) {
        const ContentsForwarding::MarginEdge edge =
            declared_margin(computed, kEdgeIds[i], element_viewport);
        if (edge.declared()) {
            out.margin[i] = edge;
        }
    }
    out.calc = calc.take(inherited.calc);
    return out;
}

ResolvedStyle resolve_style(const ComputedStyle& computed, const LayoutViewport& element_viewport,
                            const ContentsForwarding& inherited, CalcHold* calc) {
    std::optional<CalcScope> scope;
    if (calc != nullptr) {
        scope.emplace();
    }
    ResolvedStyle out;
    const DisplayKind display = resolve_display(computed);
    out.contents = display == DisplayKind::Contents;
    out.direction = keyword_is(computed, "direction", "rtl") ? Direction::Rtl : Direction::Ltr;
    const bool rtl = out.direction == Direction::Rtl;

    out.flex_direction =
        flex_direction_from(detail::read_keyword(computed, style::PropertyId::FlexDirection));
    if (display == DisplayKind::Block) {
        out.flex_direction = FlexDirection::Column;
    }

    const detail::KeywordRead wrap = detail::read_keyword(computed, style::PropertyId::FlexWrap);
    out.flex_wrap = wrap.is("wrap")           ? FlexWrap::Wrap
                    : wrap.is("wrap-reverse") ? FlexWrap::WrapReverse
                                              : FlexWrap::NoWrap;

    out.justify_content =
        justify_from(detail::read_keyword(computed, style::PropertyId::JustifyContent));
    if (detail::is_property_keyword(computed, style::PropertyId::Display, "table-cell")) {
        const detail::KeywordRead justify =
            detail::read_keyword(computed, style::PropertyId::JustifyContent);
        const detail::KeywordRead aligned =
            detail::read_keyword(computed, style::PropertyId::VerticalAlign);
        if (!justify.specified || justify.is("normal")) {
            if (aligned.is("middle")) {
                out.justify_content = Justify::Center;
            } else if (aligned.is("bottom")) {
                out.justify_content = Justify::FlexEnd;
            }
        }
    }
    out.align_items = align_from(detail::read_keyword(computed, style::PropertyId::AlignItems));
    out.align_content = align_from(detail::read_keyword(computed, style::PropertyId::AlignContent));
    const detail::KeywordRead align_self =
        detail::read_keyword(computed, style::PropertyId::AlignSelf);
    out.inline_align_self = align_self.is(detail::kInlineAlignSelf);
    out.align_self = (!align_self.specified || align_self.is("auto") || out.inline_align_self)
                         ? Align::Auto
                         : align_from(align_self);
    // Grid alignment (ADR-143 slice 5). `align_from` already gives grid's `normal`/absent initial
    // value `Stretch`, and start/end/center plus the space-* forms; the one difference from the
    // flex reading is that grid reads `justify-items`/`justify-self`, which flex does not.
    out.justify_items = align_from(detail::read_keyword(computed, style::PropertyId::JustifyItems));
    const detail::KeywordRead justify_self =
        detail::read_keyword(computed, style::PropertyId::JustifySelf);
    out.justify_self = (!justify_self.specified || justify_self.is("auto"))
                           ? Align::Auto
                           : align_from(justify_self);
    out.grid_justify_content =
        align_from(detail::read_keyword(computed, style::PropertyId::JustifyContent));

    const detail::KeywordRead position =
        detail::read_keyword(computed, style::PropertyId::Position);
    if (position.is("absolute") || position.is("fixed")) {
        out.position = Position::Absolute; // The old engine maps fixed to the same mode
    } else if (position.is("relative") || position.is("sticky")) {
        out.position = Position::Relative;
    } else {
        out.position = Position::Static;
    }

    const detail::KeywordRead overflow_x =
        detail::read_keyword(computed, style::PropertyId::OverflowX);
    const detail::KeywordRead overflow_y =
        detail::read_keyword(computed, style::PropertyId::OverflowY);
    const bool clip_x = overflow_x.is("hidden") || overflow_x.is("clip");
    const bool clip_y = overflow_y.is("hidden") || overflow_y.is("clip");
    const bool scroll_x = overflow_x.is("scroll") || overflow_x.is("auto");
    const bool scroll_y = overflow_y.is("scroll") || overflow_y.is("auto");
    // A `visible` axis beside a `hidden` one computes to `auto`, so that box scrolls as well.
    const auto visible = [](const detail::KeywordRead& read) {
        return !read.is("hidden") && !read.is("clip") && !read.is("scroll") && !read.is("auto");
    };
    out.scroll_container = scroll_x || scroll_y ||
                           (overflow_x.is("hidden") && visible(overflow_y)) ||
                           (overflow_y.is("hidden") && visible(overflow_x));
    if (clip_y) {
        out.overflow = Overflow::Hidden;
    } else if (scroll_y) {
        out.overflow = Overflow::Scroll;
    } else if (clip_x) {
        out.overflow = Overflow::Hidden;
    } else if (scroll_x) {
        out.overflow = Overflow::Scroll;
    } else {
        out.overflow = Overflow::Visible;
    }

    out.box_sizing =
        detail::is_property_keyword(computed, style::PropertyId::BoxSizing, "border-box")
            ? BoxSizing::BorderBox
            : BoxSizing::ContentBox;

    // the old engine's default dimension and flex-basis unit is Auto; `apply_dimension` leaves it
    // alone for an absent declaration and `apply_style` always sets `box-sizing`.
    const auto dimension_length = [](const std::optional<Length>& length) {
        return length && (length->is_points() || length->is_percent()) ? *length
                                                                       : Length::auto_value();
    };
    out.width = dimension_length(typed_length(computed, "width", element_viewport));
    out.height = dimension_length(typed_length(computed, "height", element_viewport));
    const auto limit_length = [](const std::optional<Length>& length) {
        return length && (length->is_points() || length->is_percent()) ? *length : Length{};
    };
    out.min_width = limit_length(typed_length(computed, "min-width", element_viewport));
    out.min_height = limit_length(typed_length(computed, "min-height", element_viewport));
    out.max_width = limit_length(typed_length(computed, "max-width", element_viewport));
    out.max_height = limit_length(typed_length(computed, "max-height", element_viewport));
    out.flex_basis = dimension_length(typed_length(computed, "flex-basis", element_viewport));

    // Size containment (issue #700): an auto axis of a query container is zero under content-box.
    if (out.box_sizing == BoxSizing::ContentBox) {
        if (contains_inline_size(computed) && has_auto_width(computed)) {
            out.contains_inline_auto = true;
            out.width = Length::points(0.0f);
        }
        if (detail::is_property_keyword(computed, style::PropertyId::ContainerType, "size") &&
            is_auto_or_absent(computed, style::PropertyId::Height)) {
            out.contains_block_auto = true;
            out.height = Length::points(0.0f);
        }
    }

    // Flex factors: the base value is what `number_property` reads (the registry's initial when
    // defaults are attached, otherwise the old engine's own default of 0), then a contents
    // ancestor's declared factor fills a factor this node does not declare itself.
    if (const auto grow = detail::number_property(computed, "flex-grow")) {
        out.flex_grow = *grow;
    }
    if (const auto shrink = detail::number_property(computed, "flex-shrink")) {
        out.flex_shrink = *shrink;
    }
    float declared_grow = 0.0f;
    float declared_shrink = 0.0f;
    if (inherited.has_grow &&
        !declared_factor(computed, style::PropertyId::FlexGrow, declared_grow)) {
        out.flex_grow = inherited.grow;
    }
    if (inherited.has_shrink &&
        !declared_factor(computed, style::PropertyId::FlexShrink, declared_shrink)) {
        out.flex_shrink = inherited.shrink;
    }

    // Aspect ratio, only while one axis is auto (issue #215).
    const bool both_axes_defined = out.width.is_defined() && out.height.is_defined();
    if (!both_axes_defined) {
        if (const auto ratio = computed.effective_typed(style::PropertyId::AspectRatio);
            ratio && ratio->tag == style::ValueTag::Number && ratio->as_float() > 0.0f) {
            out.aspect_ratio = ratio->as_float();
        }
    }

    // Margins: six edges, own declaration else inherited, collapsed to physical for the node's
    // direction.
    Length margin_edges[6];
    for (std::size_t i = 0; i < 6; ++i) {
        const ContentsForwarding::MarginEdge own =
            declared_margin(computed, kEdgeIds[i], element_viewport);
        const ContentsForwarding::MarginEdge effective = own.declared() ? own : inherited.margin[i];
        margin_edges[i] = margin_edge_length(effective);
    }
    {
        const PhysicalEdges edges = collapse_edges(margin_edges, rtl, /*auto_defined=*/true);
        out.margin = Edges{edges.left, edges.top, edges.right, edges.bottom};
    }

    // Padding: physical + logical, no auto (layout_style skips auto for padding).
    {
        Length padding_edges[6];
        for (std::size_t i = 0; i < 6; ++i) {
            const std::optional<Length> length =
                typed_length(computed, kPaddingNames[i], element_viewport);
            padding_edges[i] =
                length && (length->is_points() || length->is_percent()) ? *length : Length{};
        }
        PhysicalEdges padding = collapse_edges(padding_edges, rtl, /*auto_defined=*/false);
        apply_scrollbar_gutter(computed, element_viewport, rtl, padding);
        out.padding = Edges{padding.left, padding.top, padding.right, padding.bottom};
    }

    // Borders: physical widths, then the logical inline edges where declared.
    {
        float left =
            border_physical(computed, "border-left-width", "border-left-style", element_viewport);
        float right =
            border_physical(computed, "border-right-width", "border-right-style", element_viewport);
        const float top =
            border_physical(computed, "border-top-width", "border-top-style", element_viewport);
        const float bottom = border_physical(computed, "border-bottom-width", "border-bottom-style",
                                             element_viewport);
        const style::PropertyId start_width =
            rtl ? style::PropertyId::BorderRightWidth : style::PropertyId::BorderLeftWidth;
        const style::PropertyId start_style =
            rtl ? style::PropertyId::BorderRightStyle : style::PropertyId::BorderLeftStyle;
        const style::PropertyId end_width =
            rtl ? style::PropertyId::BorderLeftWidth : style::PropertyId::BorderRightWidth;
        const style::PropertyId end_style =
            rtl ? style::PropertyId::BorderLeftStyle : style::PropertyId::BorderRightStyle;
        if (computed.contains(style::PropertyId::BorderInlineStartWidth) ||
            computed.contains(style::PropertyId::BorderInlineStartStyle)) {
            const float value = inline_border_width(computed, "border-inline-start-width",
                                                    "border-inline-start-style", start_width,
                                                    start_style, element_viewport);
            if (rtl) {
                right = value;
            } else {
                left = value;
            }
        }
        if (computed.contains(style::PropertyId::BorderInlineEndWidth) ||
            computed.contains(style::PropertyId::BorderInlineEndStyle)) {
            const float value =
                inline_border_width(computed, "border-inline-end-width", "border-inline-end-style",
                                    end_width, end_style, element_viewport);
            if (rtl) {
                left = value;
            } else {
                right = value;
            }
        }
        out.border = Edges{Length::points(left), Length::points(top), Length::points(right),
                           Length::points(bottom)};
    }

    // Insets: physical + logical, auto kept distinct (an auto start/end inset overrides its
    // physical partner, as the old engine's Style does). A sticky box's insets are not offsets:
    // it lays out in flow and the scroll pass applies them (scene/sticky.hpp).
    if (!position.is("sticky")) {
        Length inset_edges[6];
        for (std::size_t i = 0; i < 6; ++i) {
            const std::optional<Length> length =
                typed_length(computed, kInsetNames[i], element_viewport);
            inset_edges[i] = from_typed(length);
        }
        const PhysicalEdges insets = collapse_edges(inset_edges, rtl, /*auto_defined=*/true);
        out.inset_left = insets.left;
        out.inset_top = insets.top;
        out.inset_right = insets.right;
        out.inset_bottom = insets.bottom;
    }

    out.row_gap = limit_length(typed_length(computed, "row-gap", element_viewport));
    out.column_gap = limit_length(typed_length(computed, "column-gap", element_viewport));
    // A table has no gap properties: its `border-spacing` is the spacing between the table's cell
    // borders. The two slots carry it so the table context reads a value without another layout
    // style field (the node budget is a hard ADR-143 limit).
    if (display == DisplayKind::Table) {
        resolve_detail::read_border_spacing(computed, element_viewport, out.column_gap,
                                            out.row_gap);
    }
    out.order = order_value_of(computed);
    out.sizes_to_content =
        detail::is_property_keyword(computed, style::PropertyId::FieldSizing, "content");
    if (scope) {
        *calc = scope->take(inherited.calc);
    }
    return out;
}

} // namespace tessera::ui::layout::ctx
