// SPDX-License-Identifier: MIT
//
// CSS declarations -> Yoga node style (split from layout_engine.cpp, which keeps tree building,
// text measurement and box collection).

#include "layout_length.hpp"
#include "layout_style.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scrollbar.hpp"
#include "tessera/ui/style/viewport_units.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iterator>
#include <limits>
#include <string>
#include <string_view>

namespace tessera::ui::layout::detail {

using style::ComputedStyle;

// The CSS token helpers (`lower`, `trim`, `is_keyword`, `equals_keyword`, `parse_number`) live in
// `layout_tokens.cpp`: they are the allocation-sensitive part of reading a computed value, and this
// file is at its source-size budget.

namespace {

void apply_dimension(YGNodeRef node, const ComputedStyle& style, const char* name,
                     const LayoutViewport& viewport, void (*set_points)(YGNodeRef, float),
                     void (*set_percent)(YGNodeRef, float), void (*set_auto)(YGNodeRef)) {
    const std::optional<Length> length = typed_length(style, name, viewport);
    if (!length) {
        return;
    }
    switch (length->kind) {
    case Length::Kind::Points:
        set_points(node, length->value);
        break;
    case Length::Kind::Percent:
        set_percent(node, length->value);
        break;
    case Length::Kind::Auto:
        if (set_auto != nullptr) {
            set_auto(node);
        }
        break;
    case Length::Kind::Invalid:
        break;
    }
}

// Physical edges first, then the logical inline-axis edges. Yoga resolves `Start`/`End` against the
// node's own `direction` and prefers them over the physical edge they map to, so a declared
// logical longhand overrides that physical side and an undeclared one leaves it in effect
// (stylesheet-v1 section 11).
void apply_margin(YGNodeRef node, const ComputedStyle& style, const LayoutViewport& viewport) {
    constexpr const char* names[] = {"margin-top",  "margin-right",        "margin-bottom",
                                     "margin-left", "margin-inline-start", "margin-inline-end"};
    constexpr YGEdge edges[] = {YGEdgeTop,  YGEdgeRight, YGEdgeBottom,
                                YGEdgeLeft, YGEdgeStart, YGEdgeEnd};
    for (std::size_t i = 0; i < std::size(edges); ++i) {
        const std::optional<Length> length = typed_length(style, names[i], viewport);
        if (!length) {
            continue;
        }
        switch (length->kind) {
        case Length::Kind::Points:
            YGNodeStyleSetMargin(node, edges[i], length->value);
            break;
        case Length::Kind::Percent:
            YGNodeStyleSetMarginPercent(node, edges[i], length->value);
            break;
        case Length::Kind::Auto:
            YGNodeStyleSetMarginAuto(node, edges[i]);
            break;
        case Length::Kind::Invalid:
            break;
        }
    }
}

void apply_padding(YGNodeRef node, const ComputedStyle& style, const LayoutViewport& viewport) {
    constexpr const char* names[] = {"padding-top",  "padding-right",        "padding-bottom",
                                     "padding-left", "padding-inline-start", "padding-inline-end"};
    constexpr YGEdge edges[] = {YGEdgeTop,  YGEdgeRight, YGEdgeBottom,
                                YGEdgeLeft, YGEdgeStart, YGEdgeEnd};
    for (std::size_t i = 0; i < std::size(edges); ++i) {
        const std::optional<Length> length = typed_length(style, names[i], viewport);
        if (!length) {
            continue;
        }
        if (length->kind == Length::Kind::Points) {
            YGNodeStyleSetPadding(node, edges[i], length->value);
        } else if (length->kind == Length::Kind::Percent) {
            YGNodeStyleSetPaddingPercent(node, edges[i], length->value);
        }
    }
}

// Width of one inline-axis border side in px: the logical width/style longhands override the
// physical side they map to, and an absent logical longhand falls back to that physical side (the
// same precedence Yoga applies to Start/End). A side without a painting style contributes 0.
float inline_border_width(const ComputedStyle& style, const char* logical_width,
                          const char* logical_style, const char* physical_width,
                          const char* physical_style, const LayoutViewport& viewport) {
    const bool has_logical_style = computed_property(style, logical_style) != nullptr;
    const KeywordRead border_style = has_logical_style ? read_keyword(style, logical_style)
                                                       : read_keyword(style, physical_style);
    if (!border_style.is("solid") && !border_style.is("dotted") && !border_style.is("dashed") &&
        !border_style.is("double") && !border_style.is("groove") && !border_style.is("ridge") &&
        !border_style.is("inset") && !border_style.is("outset")) {
        return 0.0f;
    }
    const bool has_logical_width = computed_property(style, logical_width) != nullptr;
    const std::optional<Length> length = has_logical_width
                                             ? typed_length(style, logical_width, viewport)
                                             : typed_length(style, physical_width, viewport);
    if (!length || length->kind != Length::Kind::Points) {
        return 0.0f;
    }
    return length->value;
}

// The width `scrollbar-gutter: stable` reserves on the inline-end edge: the thumb the container
// would paint at `scrollbar-width` (`auto` 8 px, `thin` 4 px), and 0 for `none`, which paints no
// thumb and so has nothing to reserve (CSS Scrollbars: `none` makes the box a classic
// zero-width gutter). Keeping this in step with `scrollbar_thumb_width` is the point: the reserved
// gutter and the painted overlay must be the same width, or `stable` reserves space the thumb
// never fills (a visible 4 px strip when `thin`) or the laid-out thumb overlaps the content.
float scrollbar_gutter_width(const ComputedStyle& style) {
    const KeywordRead width = read_keyword(style, style::PropertyId::ScrollbarWidth);
    if (width.is("none")) {
        return 0.0f;
    }
    if (width.is("thin")) {
        return kScrollbarThinThumbWidth;
    }
    return kOverlayScrollbarWidth;
}

// `scrollbar-gutter: stable` reserves the overlay scrollbar width on the inline-end edge
// (docs/specs/scroll-and-gestures-v1.md section 6): it is a layout input, so the content box - and
// therefore every child - narrows by that width even when the overlay is not painted. The gutter is
// added as point padding, which keeps the authored inline size under `box-sizing: border-box` and
// grows it by the gutter under `content-box` (Yoga cannot reserve space out of a content-box
// width); a percentage inline-end padding keeps its percentage only.
void apply_scrollbar_gutter(YGNodeRef node, const ComputedStyle& style,
                            const LayoutViewport& viewport) {
    if (!read_keyword(style, style::PropertyId::ScrollbarGutter).is("stable")) {
        return;
    }
    const auto is_scroll = [&style](const char* name) {
        const KeywordRead read = read_keyword(style, name);
        return read.is("scroll") || read.is("auto");
    };
    if (!is_scroll("overflow-x") && !is_scroll("overflow-y")) {
        return;
    }
    const bool rtl = read_keyword(style, style::PropertyId::Direction).is("rtl");
    const YGEdge edge = rtl ? YGEdgeLeft : YGEdgeRight;
    const std::optional<Length> length =
        typed_length(style, rtl ? "padding-left" : "padding-right", viewport);
    if (length && length->kind == Length::Kind::Percent) {
        return;
    }
    const float base = length && length->kind == Length::Kind::Points ? length->value : 0.0f;
    YGNodeStyleSetPadding(node, edge, base + scrollbar_gutter_width(style));
}

void apply_border(YGNodeRef node, const ComputedStyle& style, const LayoutViewport& viewport) {
    constexpr const char* widths[] = {"border-top-width", "border-right-width",
                                      "border-bottom-width", "border-left-width"};
    constexpr const char* styles[] = {"border-top-style", "border-right-style",
                                      "border-bottom-style", "border-left-style"};
    constexpr YGEdge edges[] = {YGEdgeTop, YGEdgeRight, YGEdgeBottom, YGEdgeLeft};
    for (std::size_t i = 0; i < std::size(edges); ++i) {
        const KeywordRead border_style = read_keyword(style, styles[i]);
        if (border_style.is("none") || border_style.is("hidden")) {
            YGNodeStyleSetBorder(node, edges[i], 0.0f);
            continue;
        }
        const std::optional<Length> length = typed_length(style, widths[i], viewport);
        if (length && length->kind == Length::Kind::Points) {
            YGNodeStyleSetBorder(node, edges[i], length->value);
        }
    }

    // A logical side only touches the Start/End edge when one of its longhands is declared; an
    // undeclared one leaves the physical Left/Right border applied above in charge.
    const bool rtl = read_keyword(style, style::PropertyId::Direction).is("rtl");
    const char* start_width = rtl ? "border-right-width" : "border-left-width";
    const char* start_style = rtl ? "border-right-style" : "border-left-style";
    const char* end_width = rtl ? "border-left-width" : "border-right-width";
    const char* end_style = rtl ? "border-left-style" : "border-right-style";
    if (computed_property(style, "border-inline-start-width") != nullptr ||
        computed_property(style, "border-inline-start-style") != nullptr) {
        YGNodeStyleSetBorder(node, YGEdgeStart,
                             inline_border_width(style, "border-inline-start-width",
                                                 "border-inline-start-style", start_width,
                                                 start_style, viewport));
    }
    if (computed_property(style, "border-inline-end-width") != nullptr ||
        computed_property(style, "border-inline-end-style") != nullptr) {
        YGNodeStyleSetBorder(node, YGEdgeEnd,
                             inline_border_width(style, "border-inline-end-width",
                                                 "border-inline-end-style", end_width, end_style,
                                                 viewport));
    }
}

void apply_position(YGNodeRef node, const ComputedStyle& style, const LayoutViewport& viewport) {
    constexpr const char* names[] = {
        "top", "right", "bottom", "left", "inset-inline-start", "inset-inline-end"};
    constexpr YGEdge edges[] = {YGEdgeTop,  YGEdgeRight, YGEdgeBottom,
                                YGEdgeLeft, YGEdgeStart, YGEdgeEnd};
    for (std::size_t i = 0; i < std::size(edges); ++i) {
        const std::optional<Length> length = typed_length(style, names[i], viewport);
        if (!length) {
            continue;
        }
        switch (length->kind) {
        case Length::Kind::Points:
            YGNodeStyleSetPosition(node, edges[i], length->value);
            break;
        case Length::Kind::Percent:
            YGNodeStyleSetPositionPercent(node, edges[i], length->value);
            break;
        case Length::Kind::Auto:
            YGNodeStyleSetPositionAuto(node, edges[i]);
            break;
        case Length::Kind::Invalid:
            break;
        }
    }
}

YGAlign align_from(const KeywordRead& value) {
    if (value.is("flex-start") || value.is("start") || value.is("left")) {
        return YGAlignFlexStart;
    }
    if (value.is("center")) {
        return YGAlignCenter;
    }
    if (value.is("flex-end") || value.is("end") || value.is("right")) {
        return YGAlignFlexEnd;
    }
    if (value.is("baseline")) {
        return YGAlignBaseline;
    }
    if (value.is("space-between")) {
        return YGAlignSpaceBetween;
    }
    if (value.is("space-around")) {
        return YGAlignSpaceAround;
    }
    if (value.is("space-evenly")) {
        return YGAlignSpaceEvenly;
    }
    return YGAlignStretch;
}

YGAlign align_self_from(const KeywordRead& value) {
    if ((value.typed.empty() && value.text == nullptr) || value.is("auto") ||
        value.is(kInlineAlignSelf)) {
        return YGAlignAuto;
    }
    return align_from(value);
}

YGJustify justify_from(const KeywordRead& value) {
    if (value.is("center")) {
        return YGJustifyCenter;
    }
    if (value.is("flex-end") || value.is("end") || value.is("right")) {
        return YGJustifyFlexEnd;
    }
    if (value.is("space-between")) {
        return YGJustifySpaceBetween;
    }
    if (value.is("space-around")) {
        return YGJustifySpaceAround;
    }
    if (value.is("space-evenly")) {
        return YGJustifySpaceEvenly;
    }
    return YGJustifyFlexStart;
}

YGFlexDirection flex_direction_from(const KeywordRead& value) {
    if (value.is("column")) {
        return YGFlexDirectionColumn;
    }
    if (value.is("column-reverse")) {
        return YGFlexDirectionColumnReverse;
    }
    if (value.is("row-reverse")) {
        return YGFlexDirectionRowReverse;
    }
    return YGFlexDirectionRow;
}

} // namespace

void apply_style(YGNodeRef node, const ComputedStyle& style, const LayoutViewport& viewport) {
    const KeywordRead display = read_keyword(style, style::PropertyId::Display);
    if (display.is("none")) {
        YGNodeStyleSetDisplay(node, YGDisplayNone);
    } else if (display.is("contents")) {
        YGNodeStyleSetDisplay(node, YGDisplayContents);
    } else {
        YGNodeStyleSetDisplay(node, YGDisplayFlex);
        // A table cell or caption is a block box: its content stacks and stretches in the cell.
        // `list-item` is the same block flow; the marker is generated at paint time
        // (docs/design/counters.md).
        if (display.is("block") || display.is("table-cell") || display.is("table-caption") ||
            display.is("list-item")) {
            YGNodeStyleSetFlexDirection(node, YGFlexDirectionColumn);
            YGNodeStyleSetAlignItems(node, YGAlignStretch);
        } else {
            YGNodeStyleSetFlexDirection(
                node, flex_direction_from(read_keyword(style, style::PropertyId::FlexDirection)));
        }
    }

    const KeywordRead wrap = read_keyword(style, style::PropertyId::FlexWrap);
    if (wrap.is("wrap")) {
        YGNodeStyleSetFlexWrap(node, YGWrapWrap);
    } else if (wrap.is("wrap-reverse")) {
        YGNodeStyleSetFlexWrap(node, YGWrapWrapReverse);
    }

    const KeywordRead justify = read_keyword(style, style::PropertyId::JustifyContent);
    YGNodeStyleSetJustifyContent(node, justify_from(justify));
    if (display.is("table-cell")) {
        // `vertical-align` on a cell places its content in the row's height; the cell is a column
        // box, so that is the main axis (an authored `justify-content` still wins).
        const KeywordRead aligned = read_keyword(style, style::PropertyId::VerticalAlign);
        if ((justify.text == nullptr && justify.typed.empty()) || justify.is("normal")) {
            if (aligned.is("middle")) {
                YGNodeStyleSetJustifyContent(node, YGJustifyCenter);
            } else if (aligned.is("bottom")) {
                YGNodeStyleSetJustifyContent(node, YGJustifyFlexEnd);
            }
        }
    }
    YGNodeStyleSetAlignItems(node, align_from(read_keyword(style, style::PropertyId::AlignItems)));
    YGNodeStyleSetAlignContent(node,
                               align_from(read_keyword(style, style::PropertyId::AlignContent)));
    YGNodeStyleSetAlignSelf(node,
                            align_self_from(read_keyword(style, style::PropertyId::AlignSelf)));

    const KeywordRead position = read_keyword(style, style::PropertyId::Position);
    if (position.is("absolute") || position.is("fixed")) {
        YGNodeStyleSetPositionType(node, YGPositionTypeAbsolute);
    } else if (position.is("relative") || position.is("sticky")) {
        YGNodeStyleSetPositionType(node, YGPositionTypeRelative);
    } else {
        YGNodeStyleSetPositionType(node, YGPositionTypeStatic);
    }

    const KeywordRead overflow_x = read_keyword(style, style::PropertyId::OverflowX);
    const KeywordRead overflow_y = read_keyword(style, style::PropertyId::OverflowY);
    const bool clip_x = overflow_x.is("hidden") || overflow_x.is("clip");
    const bool clip_y = overflow_y.is("hidden") || overflow_y.is("clip");
    const bool scroll_x = overflow_x.is("scroll") || overflow_x.is("auto");
    const bool scroll_y = overflow_y.is("scroll") || overflow_y.is("auto");
    if (clip_y) {
        YGNodeStyleSetOverflow(node, YGOverflowHidden);
    } else if (scroll_y) {
        YGNodeStyleSetOverflow(node, YGOverflowScroll);
    } else if (clip_x) {
        YGNodeStyleSetOverflow(node, YGOverflowHidden);
    } else if (scroll_x) {
        YGNodeStyleSetOverflow(node, YGOverflowScroll);
    }

    YGNodeStyleSetDirection(node, read_keyword(style, style::PropertyId::Direction).is("rtl")
                                      ? YGDirectionRTL
                                      : YGDirectionLTR);

    const bool border_box = read_keyword(style, style::PropertyId::BoxSizing).is("border-box");
    const style::StyleValue box_sizing = computed_property(style, "box-sizing");
    YGNodeStyleSetBoxSizing(node, border_box ? YGBoxSizingBorderBox : YGBoxSizingContentBox);

    apply_dimension(node, style, "width", viewport, YGNodeStyleSetWidth, YGNodeStyleSetWidthPercent,
                    YGNodeStyleSetWidthAuto);
    if (table_declared_content_height(style, viewport) >= 0.0f) {
        // The measure callback sizes the wrapper as this height plus the captions.
        YGNodeStyleSetHeightAuto(node);
    } else {
        apply_dimension(node, style, "height", viewport, YGNodeStyleSetHeight,
                        YGNodeStyleSetHeightPercent, YGNodeStyleSetHeightAuto);
    }
    apply_size_containment(node, style, box_sizing);
    apply_dimension(node, style, "min-width", viewport, YGNodeStyleSetMinWidth,
                    YGNodeStyleSetMinWidthPercent, nullptr);
    apply_dimension(node, style, "min-height", viewport, YGNodeStyleSetMinHeight,
                    YGNodeStyleSetMinHeightPercent, nullptr);
    apply_dimension(node, style, "max-width", viewport, YGNodeStyleSetMaxWidth,
                    YGNodeStyleSetMaxWidthPercent, nullptr);
    apply_dimension(node, style, "max-height", viewport, YGNodeStyleSetMaxHeight,
                    YGNodeStyleSetMaxHeightPercent, nullptr);
    apply_dimension(node, style, "flex-basis", viewport, YGNodeStyleSetFlexBasis,
                    YGNodeStyleSetFlexBasisPercent, YGNodeStyleSetFlexBasisAuto);

    if (const auto grow = number_property(style, "flex-grow")) {
        YGNodeStyleSetFlexGrow(node, *grow);
    }
    if (const auto shrink = number_property(style, "flex-shrink")) {
        YGNodeStyleSetFlexShrink(node, *shrink);
    }

    // CSS applies the ratio only while one axis is `auto`; an explicit `width` and `height` both
    // win. Yoga's flex cross-size pass lets a ratio override a definite cross size, so the ratio is
    // not installed at all when both axes are already definite (issue #215).
    const auto is_defined_length = [](const std::optional<Length>& length) {
        return length &&
               (length->kind == Length::Kind::Points || length->kind == Length::Kind::Percent);
    };
    const bool both_axes_defined = is_defined_length(typed_length(style, "width", viewport)) &&
                                   is_defined_length(typed_length(style, "height", viewport));
    if (!both_axes_defined) {
        bool handled = false;
        float ratio = 0.0f;
        if (const auto aspect_ratio = style.effective_typed(style::PropertyId::AspectRatio)) {
            if (aspect_ratio->tag == style::ValueTag::Number) {
                ratio = aspect_ratio->as_float();
                handled = true;
            } else if (aspect_ratio->tag == style::ValueTag::Keyword ||
                       aspect_ratio->tag == style::ValueTag::InlineKeyword) {
                handled = true; // `auto` and other keywords install no ratio
            }
        }
        if (!handled) {
            const auto raw_ratio = computed_property(style, "aspect-ratio");
            if (raw_ratio != nullptr) {
                const std::string value = trim(*raw_ratio);
                const std::size_t slash = value.find('/');
                if (slash == std::string::npos) {
                    if (parse_number(value, ratio) && ratio > 0.0f) {
                        YGNodeStyleSetAspectRatio(node, ratio);
                    }
                } else {
                    float numerator = 0.0f;
                    float denominator = 0.0f;
                    if (parse_number(std::string_view(value).substr(0, slash), numerator) &&
                        parse_number(std::string_view(value).substr(slash + 1), denominator) &&
                        denominator > 0.0f) {
                        ratio = numerator / denominator;
                    }
                }
            }
            handled = true;
        }
        if (handled && ratio > 0.0f) {
            YGNodeStyleSetAspectRatio(node, ratio);
        }
    }

    apply_margin(node, style, viewport);
    apply_padding(node, style, viewport);
    apply_scrollbar_gutter(node, style, viewport);
    apply_border(node, style, viewport);
    apply_position(node, style, viewport);

    constexpr const char* gap_names[] = {"row-gap", "column-gap"};
    constexpr YGGutter gutters[] = {YGGutterRow, YGGutterColumn};
    for (std::size_t i = 0; i < 2; ++i) {
        const std::optional<Length> length = typed_length(style, gap_names[i], viewport);
        if (!length) {
            continue;
        }
        if (length->kind == Length::Kind::Points) {
            YGNodeStyleSetGap(node, gutters[i], length->value);
        } else if (length->kind == Length::Kind::Percent) {
            YGNodeStyleSetGapPercent(node, gutters[i], length->value);
        }
    }
}

} // namespace tessera::ui::layout::detail
