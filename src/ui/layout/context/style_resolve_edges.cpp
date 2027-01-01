// SPDX-License-Identifier: MIT
//
// ComputedStyle -> physical edges, borders and the scrollbar gutter for the formatting-context
// layer. Split from style_resolve.cpp to keep both under the source-size limit.

#include "context/style_resolve_internal.hpp"
#include "layout_length.hpp"
#include "layout_style.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scrollbar.hpp"

#include <cstddef>
#include <optional>

namespace tessera::ui::layout::ctx::resolve_detail {

namespace {

using style::ComputedStyle;

bool defined_for_resolve(const Length& length, bool auto_defined) noexcept {
    return length.is_defined() || (auto_defined && length.is_auto());
}

} // namespace

PhysicalEdges collapse_edges(const Length edges[6], bool rtl, bool auto_defined) noexcept {
    const auto is_set = [auto_defined](const Length& value) {
        return defined_for_resolve(value, auto_defined);
    };
    PhysicalEdges out;
    out.top = edges[0];
    out.bottom = edges[2];
    if (!rtl) {
        out.left = is_set(edges[4]) ? edges[4] : edges[3];
        out.right = is_set(edges[5]) ? edges[5] : edges[1];
    } else {
        out.left = is_set(edges[5]) ? edges[5] : edges[3];
        out.right = is_set(edges[4]) ? edges[4] : edges[1];
    }
    return out;
}

// One edge's declared value as layout_style.cpp / layout_block_fill.cpp read it: only when the
// style holds the property itself, so a registry default is not mistaken for an authored one.
ContentsForwarding::MarginEdge declared_margin(const ComputedStyle& computed, style::PropertyId id,
                                               const LayoutViewport& viewport) {
    ContentsForwarding::MarginEdge out;
    if (!computed.contains(id)) {
        return out;
    }
    const std::optional<Length> length = typed_length(computed, id, viewport);
    if (!length) {
        return out;
    }
    switch (length->kind) {
    case Length::Kind::Points:
        out = {length->value, ContentsForwarding::MarginEdge::Kind::Points};
        break;
    case Length::Kind::Percent:
        out = {length->value, ContentsForwarding::MarginEdge::Kind::Percent};
        break;
    case Length::Kind::Calc:
        out = {length->value, ContentsForwarding::MarginEdge::Kind::Calc};
        break;
    case Length::Kind::Auto:
        out = {0.0f, ContentsForwarding::MarginEdge::Kind::Auto};
        break;
    case Length::Kind::Invalid:
        break;
    }
    return out;
}

Length margin_edge_length(const ContentsForwarding::MarginEdge& edge) {
    switch (edge.kind) {
    case ContentsForwarding::MarginEdge::Kind::Points:
        return Length::points(edge.value);
    case ContentsForwarding::MarginEdge::Kind::Percent:
        return Length::percent(edge.value);
    case ContentsForwarding::MarginEdge::Kind::Calc:
        return Length{Length::Kind::Calc, edge.value};
    case ContentsForwarding::MarginEdge::Kind::Auto:
        return Length::auto_value();
    case ContentsForwarding::MarginEdge::Kind::Undeclared:
        break;
    }
    return Length{};
}
float border_physical(const ComputedStyle& computed, style::PropertyRef width_name,
                      style::PropertyRef style_name, const LayoutViewport& viewport) {
    const detail::KeywordRead border_style = detail::read_keyword(computed, style_name);
    if (border_style.is("none") || border_style.is("hidden")) {
        return 0.0f;
    }
    const std::optional<Length> width = typed_length(computed, width_name, viewport);
    return width && width->is_points() ? width->value : 0.0f;
}

float inline_border_width(const ComputedStyle& computed, style::PropertyRef logical_width,
                          style::PropertyRef logical_style, style::PropertyRef physical_width,
                          style::PropertyRef physical_style, const LayoutViewport& viewport) {
    const bool has_logical_style = computed.contains(logical_style.id);
    const detail::KeywordRead border_style = has_logical_style
                                                 ? detail::read_keyword(computed, logical_style)
                                                 : detail::read_keyword(computed, physical_style);
    if (!border_style.is("solid") && !border_style.is("dotted") && !border_style.is("dashed") &&
        !border_style.is("double") && !border_style.is("groove") && !border_style.is("ridge") &&
        !border_style.is("inset") && !border_style.is("outset")) {
        return 0.0f;
    }
    const bool has_logical_width = computed.contains(logical_width.id);
    const std::optional<Length> length = has_logical_width
                                             ? typed_length(computed, logical_width, viewport)
                                             : typed_length(computed, physical_width, viewport);
    if (!length || !length->is_points()) {
        return 0.0f;
    }
    return length->value;
}

float scrollbar_gutter_width(const ComputedStyle& computed) {
    const detail::KeywordRead width =
        detail::read_keyword(computed, style::PropertyId::ScrollbarWidth);
    if (width.is("none")) {
        return 0.0f;
    }
    if (width.is("thin")) {
        return kScrollbarThinThumbWidth;
    }
    return kOverlayScrollbarWidth;
}

void apply_scrollbar_gutter(const ComputedStyle& computed, const LayoutViewport& viewport, bool rtl,
                            PhysicalEdges& padding) {
    if (!detail::read_keyword(computed, style::PropertyId::ScrollbarGutter).is("stable")) {
        return;
    }
    const auto is_scroll = [&computed](style::PropertyRef name) {
        const detail::KeywordRead read = detail::read_keyword(computed, name);
        return read.is("scroll") || read.is("auto");
    };
    if (!is_scroll("overflow-x") && !is_scroll("overflow-y")) {
        return;
    }
    const style::PropertyId side_name =
        rtl ? style::PropertyId::PaddingLeft : style::PropertyId::PaddingRight;
    const std::optional<Length> length = typed_length(computed, side_name, viewport);
    if (length && length->is_percent()) {
        return;
    }
    const float base = length && length->is_points() ? length->value : 0.0f;
    Length& target = rtl ? padding.left : padding.right;
    target = Length::points(base + scrollbar_gutter_width(computed));
}
} // namespace tessera::ui::layout::ctx::resolve_detail
