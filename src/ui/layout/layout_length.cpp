// SPDX-License-Identifier: MIT
//
// See layout_length.hpp for why this is its own unit.

#include "layout_length.hpp"
#include "layout_style.hpp"
#include "tessera/ui/style/parse_counters.hpp"
#include "tessera/ui/style/viewport_units.hpp"

#include <algorithm>
#include <cctype>

namespace tessera::ui::layout {

using detail::is_keyword;
using detail::lower;
using detail::parse_number;
using detail::trim;
using style::ComputedStyle;

style::StyleValue computed_property(const ComputedStyle& style, const char* name) {
    return style.find(name);
}

namespace {
thread_local std::uint64_t g_viewport_unit_reads = 0;
} // namespace

std::uint64_t viewport_unit_reads() noexcept {
    return g_viewport_unit_reads;
}

std::optional<Length> typed_length(const style::ComputedStyle& style, const char* name,
                                   const LayoutViewport& viewport) {
    const style::PropertyId id = style::property_id(name);
    if (id != style::PropertyId::Count) {
        if (const auto typed = style.effective_typed(id)) {
            switch (typed->tag) {
            case style::ValueTag::Length:
                if (typed->unit == style::Unit::Px) {
                    return Length{Length::Kind::Points, typed->as_float()};
                }
                break;
            case style::ValueTag::Percent:
                return Length{Length::Kind::Percent, typed->as_float()};
            case style::ValueTag::Number:
                return Length{Length::Kind::Points, typed->as_float()};
            case style::ValueTag::Keyword:
            case style::ValueTag::InlineKeyword:
                return style.typed_keyword(id) == "auto"
                           ? std::optional<Length>{Length{Length::Kind::Auto, 0.0f}}
                           : std::optional<Length>{};
            default:
                break;
            }
            return std::nullopt;
        }
    }
    const style::StyleValue value = computed_property(style, name);
    if (value == nullptr) {
        return std::nullopt;
    }
    return parse_length(*value, viewport);
}

Length parse_length(std::string_view text, const LayoutViewport& viewport) {
    tessera::ui::style::count_parse(tessera::ui::style::ParseKind::Length);
    const std::string token = lower(trim(text));
    if (token == "auto") {
        return Length{Length::Kind::Auto, 0.0f};
    }
    if (token.empty()) {
        return {};
    }

    if (token.back() == '%') {
        float value = 0.0f;
        if (!parse_number(std::string_view(token).substr(0, token.size() - 1), value)) {
            return {};
        }
        return Length{Length::Kind::Percent, value};
    }

    std::size_t unit_start = 0;
    while (unit_start < token.size() &&
           (std::isdigit(static_cast<unsigned char>(token[unit_start])) != 0 ||
            token[unit_start] == '.' || token[unit_start] == '+' || token[unit_start] == '-')) {
        ++unit_start;
    }
    const std::string_view unit(token.data() + unit_start, token.size() - unit_start);
    float value = 0.0f;
    if (!parse_number(std::string_view(token).substr(0, unit_start), value)) {
        return {};
    }

    if (unit.empty() || unit == "px") {
        return Length{Length::Kind::Points, value};
    }
    if (unit == "rem" || unit == "em") {
        return Length{Length::Kind::Points, value * (unit == "em" ? viewport.font_size : 16.0f)};
    }
    // Container-query units (stylesheet-v1 `@container` row). They resolve against the nearest
    // eligible ancestor container, never the viewport: with no eligible container - or a block
    // axis an `inline-size` container does not contain - the declaration is invalid at
    // computed-value time, so the caller keeps the property's initial/inherited value.
    if (unit.starts_with("cq")) {
        const ContainerUnits& container = viewport.container;
        if (!container.valid) {
            return {};
        }
        const float percent = value / 100.0f;
        // Writing mode is horizontal-only in the engine, so the inline axis is width and the
        // block axis is height (docs/specs/stylesheet-v1.md).
        if (unit == "cqw" || unit == "cqi") {
            return Length{Length::Kind::Points, container.width * percent};
        }
        if (unit == "cqh" || unit == "cqb") {
            if (!container.height_valid) {
                return {};
            }
            return Length{Length::Kind::Points, container.height * percent};
        }
        if (unit == "cqmin" || unit == "cqmax") {
            if (!container.height_valid) {
                return {};
            }
            const float extent = unit == "cqmin" ? std::min(container.width, container.height)
                                                 : std::max(container.width, container.height);
            return Length{Length::Kind::Points, extent * percent};
        }
        return {};
    }
    // Every viewport unit comes from the one shared table (issue #691), so layout, grid and
    // `@media` accept exactly the same set - including `vmin`, `vmax` and the small/large/dynamic
    // family, which used to fail to parse here even though the spec lists them as V1.
    style::ViewportSize size = style::ViewportSize::Default;
    style::ViewportAxis axis = style::ViewportAxis::Width;
    if (style::parse_viewport_unit(unit, size, axis)) {
        ++g_viewport_unit_reads;
        style::ViewportUnits units;
        units.width = viewport.width;
        units.height = viewport.height;
        units.font_size = viewport.font_size;
        return Length{Length::Kind::Points, static_cast<float>(style::resolve_viewport_length(
                                                style::ViewportLength{size, axis, value}, units))};
    }
    if (unit == "pt") {
        return Length{Length::Kind::Points, value * 4.0f / 3.0f};
    }
    return {};
}

// The CSS initial value of `width`/`height` is `auto`, and so is an undeclared property.
namespace {

bool is_auto_dimension(style::StyleValue value) {
    return value == nullptr || is_keyword(value, "auto");
}

} // namespace

bool contains_inline_size(const style::ComputedStyle& style) {
    return detail::is_property_keyword(style, style::PropertyId::ContainerType, "inline-size") ||
           detail::is_property_keyword(style, style::PropertyId::ContainerType, "size");
}

bool has_auto_width(const style::ComputedStyle& style) {
    const std::string_view typed = style.typed_keyword(style::PropertyId::Width);
    if (!typed.empty()) {
        return typed == "auto";
    }
    return is_auto_dimension(computed_property(style, "width"));
}

void apply_size_containment(YGNodeRef node, const style::ComputedStyle& style,
                            style::StyleValue box_sizing) {
    const auto container_type = computed_property(style, "container-type");
    const bool contain_inline = contains_inline_size(style);
    const bool contain_block = is_keyword(container_type, "size");
    if (is_keyword(box_sizing, "border-box")) {
        return; // `border-box` would fold the padding into the zero and collapse the box
    }
    if (contain_inline && is_auto_dimension(computed_property(style, "width"))) {
        YGNodeStyleSetWidth(node, 0.0f);
    }
    if (contain_block && is_auto_dimension(computed_property(style, "height"))) {
        YGNodeStyleSetHeight(node, 0.0f);
    }
}

} // namespace tessera::ui::layout
