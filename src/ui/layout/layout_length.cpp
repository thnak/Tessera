// SPDX-License-Identifier: MIT
//
// Reading a computed CSS length (layout_length.hpp). ADR-085 slice 7f: every length is typed, so
// this resolves the typed unit against the layout viewport with no text parse.

#include "layout_length.hpp"
#include "layout_style.hpp"
#include "tessera/ui/style/viewport_units.hpp"

#include <algorithm>
#include <cstdint>

namespace tessera::ui::layout {

using style::ComputedStyle;

namespace {

thread_local std::uint64_t g_viewport_unit_reads = 0;

constexpr float kRootFontSize = 16.0f;

bool viewport_unit_axes(style::Unit unit, style::ViewportSize& size,
                        style::ViewportAxis& axis) noexcept {
    switch (unit) {
    case style::Unit::Vw:
        size = style::ViewportSize::Default;
        axis = style::ViewportAxis::Width;
        return true;
    case style::Unit::Vh:
        size = style::ViewportSize::Default;
        axis = style::ViewportAxis::Height;
        return true;
    case style::Unit::Vmin:
        size = style::ViewportSize::Default;
        axis = style::ViewportAxis::Min;
        return true;
    case style::Unit::Vmax:
        size = style::ViewportSize::Default;
        axis = style::ViewportAxis::Max;
        return true;
    case style::Unit::Svw:
        size = style::ViewportSize::Small;
        axis = style::ViewportAxis::Width;
        return true;
    case style::Unit::Svh:
        size = style::ViewportSize::Small;
        axis = style::ViewportAxis::Height;
        return true;
    case style::Unit::Svmin:
        size = style::ViewportSize::Small;
        axis = style::ViewportAxis::Min;
        return true;
    case style::Unit::Svmax:
        size = style::ViewportSize::Small;
        axis = style::ViewportAxis::Max;
        return true;
    case style::Unit::Lvw:
        size = style::ViewportSize::Large;
        axis = style::ViewportAxis::Width;
        return true;
    case style::Unit::Lvh:
        size = style::ViewportSize::Large;
        axis = style::ViewportAxis::Height;
        return true;
    case style::Unit::Lvmin:
        size = style::ViewportSize::Large;
        axis = style::ViewportAxis::Min;
        return true;
    case style::Unit::Lvmax:
        size = style::ViewportSize::Large;
        axis = style::ViewportAxis::Max;
        return true;
    case style::Unit::Dvw:
        size = style::ViewportSize::Dynamic;
        axis = style::ViewportAxis::Width;
        return true;
    case style::Unit::Dvh:
        size = style::ViewportSize::Dynamic;
        axis = style::ViewportAxis::Height;
        return true;
    case style::Unit::Dvmin:
        size = style::ViewportSize::Dynamic;
        axis = style::ViewportAxis::Min;
        return true;
    case style::Unit::Dvmax:
        size = style::ViewportSize::Dynamic;
        axis = style::ViewportAxis::Max;
        return true;
    default:
        return false;
    }
}

Length resolve_relative(style::Unit unit, float value, const LayoutViewport& viewport) {
    switch (unit) {
    case style::Unit::Em:
        return Length{Length::Kind::Points, value * viewport.font_size};
    case style::Unit::Rem:
        return Length{Length::Kind::Points, value * kRootFontSize};
    case style::Unit::Pt:
        return Length{Length::Kind::Points, value * 4.0f / 3.0f};
    case style::Unit::Cqw:
    case style::Unit::Cqi: {
        const ContainerUnits& container = viewport.container;
        return container.valid ? Length{Length::Kind::Points, container.width * value / 100.0f}
                               : Length{};
    }
    case style::Unit::Cqh:
    case style::Unit::Cqb: {
        const ContainerUnits& container = viewport.container;
        if (!container.valid || !container.height_valid) {
            return Length{};
        }
        return Length{Length::Kind::Points, container.height * value / 100.0f};
    }
    case style::Unit::Cqmin:
    case style::Unit::Cqmax: {
        const ContainerUnits& container = viewport.container;
        if (!container.valid || !container.height_valid) {
            return Length{};
        }
        // Writing mode is horizontal-only in the engine, so the inline axis is width and the block
        // axis is height (docs/specs/stylesheet-v1.md).
        const float extent = unit == style::Unit::Cqmin
                                 ? std::min(container.width, container.height)
                                 : std::max(container.width, container.height);
        return Length{Length::Kind::Points, extent * value / 100.0f};
    }
    default:
        break;
    }
    style::ViewportSize size = style::ViewportSize::Default;
    style::ViewportAxis axis = style::ViewportAxis::Width;
    if (viewport_unit_axes(unit, size, axis)) {
        ++g_viewport_unit_reads;
        style::ViewportUnits units;
        units.width = viewport.width;
        units.height = viewport.height;
        units.font_size = viewport.font_size;
        return Length{Length::Kind::Points, static_cast<float>(style::resolve_viewport_length(
                                                style::ViewportLength{size, axis, value}, units))};
    }
    return Length{};
}

} // namespace

std::uint64_t viewport_unit_reads() noexcept {
    return g_viewport_unit_reads;
}

Length resolve_typed_length(const style::ComputedValue& typed, const LayoutViewport& viewport) {
    switch (typed.tag) {
    case style::ValueTag::Length:
        if (typed.unit == style::Unit::Px) {
            return Length{Length::Kind::Points, typed.as_float()};
        }
        return resolve_relative(typed.unit, typed.as_float(), viewport);
    case style::ValueTag::Percent:
        return Length{Length::Kind::Percent, typed.as_float()};
    case style::ValueTag::Number:
        return Length{Length::Kind::Points, typed.as_float()};
    case style::ValueTag::Integer:
        return Length{Length::Kind::Points,
                      static_cast<float>(static_cast<std::int32_t>(typed.payload))};
    default:
        return Length{};
    }
}

std::optional<Length> typed_length(const ComputedStyle& style, const char* name,
                                   const LayoutViewport& viewport) {
    const style::PropertyId id = style::property_id(name);
    if (id == style::PropertyId::Count) {
        return std::nullopt;
    }
    const std::optional<style::ComputedValue> typed = style.effective_typed(id);
    if (!typed) {
        return std::nullopt;
    }
    if (typed->tag == style::ValueTag::Keyword || typed->tag == style::ValueTag::InlineKeyword) {
        return style::keyword_equals(style.typed_keyword(id), "auto")
                   ? std::optional<Length>{Length{Length::Kind::Auto, 0.0f}}
                   : std::optional<Length>{};
    }
    const Length length = resolve_typed_length(*typed, viewport);
    if (length.kind == Length::Kind::Invalid) {
        return std::nullopt;
    }
    return length;
}

bool contains_inline_size(const ComputedStyle& style) {
    return detail::is_property_keyword(style, style::PropertyId::ContainerType, "inline-size") ||
           detail::is_property_keyword(style, style::PropertyId::ContainerType, "size");
}

namespace {

// The CSS initial value of `width`/`height` is `auto`, and so is an undeclared property: a
// hand-built style (no defaults attached) has no entry at all, which means the same as `auto`.
bool is_auto_or_absent(const ComputedStyle& style, style::PropertyId id) {
    if (const auto typed = style.effective_typed(id)) {
        if (typed->tag != style::ValueTag::Keyword &&
            typed->tag != style::ValueTag::InlineKeyword) {
            return false;
        }
        return style.typed_keyword(id) == "auto";
    }
    const style::StyleValue value = style.find(id);
    return value == nullptr || detail::equals_keyword(*value, "auto");
}

} // namespace

bool has_auto_width(const ComputedStyle& style) {
    return is_auto_or_absent(style, style::PropertyId::Width);
}

void apply_size_containment(YGNodeRef node, const ComputedStyle& style) {
    if (detail::is_property_keyword(style, style::PropertyId::BoxSizing, "border-box")) {
        return; // `border-box` would fold the padding into the zero and collapse the box
    }
    const bool contain_inline = contains_inline_size(style);
    const bool contain_block =
        detail::is_property_keyword(style, style::PropertyId::ContainerType, "size");
    if (contain_inline && has_auto_width(style)) {
        YGNodeStyleSetWidth(node, 0.0f);
    }
    if (contain_block && is_auto_or_absent(style, style::PropertyId::Height)) {
        YGNodeStyleSetHeight(node, 0.0f);
    }
}

} // namespace tessera::ui::layout
