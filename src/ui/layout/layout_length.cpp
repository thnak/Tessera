// SPDX-License-Identifier: MIT
//
// Reading a computed CSS length (layout_length.hpp). ADR-085 slice 7f: every length is typed, so
// this resolves the typed unit against the layout viewport with no text parse.

#include "calc_length.hpp"
#include "layout_length.hpp"
#include "layout_style.hpp"
#include "tessera/foundation/value/aggregate_values.hpp"
#include "tessera/foundation/value/keyword.hpp"
#include "tessera/ui/style/query/length_math.hpp"

#include <algorithm>
#include <cstdint>
#include <utility>

namespace tessera::ui::layout {

using style::ComputedStyle;

namespace {

thread_local std::uint64_t g_viewport_unit_reads = 0;

style::LengthContext context_of(const LayoutViewport& viewport) noexcept {
    style::LengthContext context;
    context.viewport_width = viewport.width;
    context.viewport_height = viewport.height;
    context.has_viewport = true;
    context.font_size = viewport.font_size;
    context.container_width = viewport.container.width;
    context.container_height = viewport.container.height;
    context.has_container = viewport.container.valid;
    context.has_container_height = viewport.container.valid && viewport.container.height_valid;
    return context;
}

Length points_of(const std::optional<float>& value, const style::LengthDependencies& used) {
    if (used.viewport) {
        ++g_viewport_unit_reads;
    }
    return value ? Length{Length::Kind::Points, *value} : Length{};
}

Length resolve_relative(style::Unit unit, float value, const LayoutViewport& viewport) {
    style::LengthDependencies used;
    const auto points = style::resolve_length_unit(unit, value, context_of(viewport), used);
    return points_of(points, used);
}

// Properties a math function may make negative; every other length clamps at zero, as CSS clamps a
// math function to the property's allowed range.
bool allows_negative(style::PropertyId id) noexcept {
    switch (id) {
    case style::PropertyId::MarginTop:
    case style::PropertyId::MarginRight:
    case style::PropertyId::MarginBottom:
    case style::PropertyId::MarginLeft:
    case style::PropertyId::MarginInlineStart:
    case style::PropertyId::MarginInlineEnd:
    case style::PropertyId::Top:
    case style::PropertyId::Right:
    case style::PropertyId::Bottom:
    case style::PropertyId::Left:
    case style::PropertyId::InsetInlineStart:
    case style::PropertyId::InsetInlineEnd:
        return true;
    default:
        return false;
    }
}

// A function that mixes a percentage waits for layout: every other operand becomes px here.
std::optional<Length> percent_math_length(const style::LengthMathValue& math, style::PropertyId id,
                                          const LayoutViewport& viewport) {
    style::LengthMathValue program = math;
    style::LengthDependencies used;
    const style::LengthContext context = context_of(viewport);
    bool valid = true;
    for (style::LengthMathOp& op : program.ops) {
        if (op.code != style::LengthMathOp::Code::Length) {
            continue;
        }
        const auto points = style::resolve_length_unit(op.unit, op.value, context, used);
        valid = valid && points.has_value();
        op.value = points.value_or(0.0f);
        op.unit = style::Unit::Px;
    }
    if (used.viewport) {
        ++g_viewport_unit_reads;
    }
    if (!valid) {
        return std::nullopt;
    }
    const Length length = make_calc_length(std::move(program), !allows_negative(id));
    if (length.kind == Length::Kind::Invalid) {
        return std::nullopt;
    }
    return length;
}

std::optional<Length> math_length(const ComputedStyle& style, style::PropertyId id,
                                  const LayoutViewport& viewport) {
    const style::AggregateValue* aggregate = style.aggregate(id);
    const auto* math =
        aggregate != nullptr ? std::get_if<style::LengthMathValue>(aggregate) : nullptr;
    if (math == nullptr) {
        return std::nullopt;
    }
    if (math->has_percent()) {
        return percent_math_length(*math, id, viewport);
    }
    style::LengthDependencies used;
    const auto points = style::evaluate_length_math(*math, context_of(viewport), used);
    Length length = points_of(points, used);
    if (length.kind == Length::Kind::Invalid) {
        return std::nullopt;
    }
    if (!allows_negative(id)) {
        length.value = std::max(length.value, 0.0f);
    }
    return length;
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

std::optional<Length> typed_length(const ComputedStyle& style, style::PropertyId id,
                                   const LayoutViewport& viewport) {
    if (id == style::PropertyId::Count) {
        return std::nullopt;
    }
    const std::optional<style::ComputedValue> typed = style.effective_typed(id);
    if (!typed) {
        return std::nullopt;
    }
    if (typed->tag == style::ValueTag::Ref || typed->tag == style::ValueTag::InlineRef) {
        return math_length(style, id, viewport);
    }
    if (typed->tag == style::ValueTag::Keyword || typed->tag == style::ValueTag::InlineKeyword) {
        return style.keyword(id) == style::Keyword::Auto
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
    if (!style.effective_typed(id).has_value() && style.find(id) == nullptr) {
        return true;
    }
    return detail::read_keyword(style, id).is("auto");
}

} // namespace

bool has_auto_width(const ComputedStyle& style) {
    return is_auto_or_absent(style, style::PropertyId::Width);
}

} // namespace tessera::ui::layout
