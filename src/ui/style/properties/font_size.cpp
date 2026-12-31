// SPDX-License-Identifier: MIT
//
// Computed-value-time resolution of `font-size` to px (issue #608). ADR-085 slice 7f: reads and
// writes the typed delta only, so no text parser runs when a style is computed.

#include "tessera/foundation/value/aggregate_values.hpp"
#include "tessera/ui/style/properties/cascade.hpp"

#include <algorithm>

namespace tessera::ui::style {
namespace {

constexpr float kRootFontSize = 16.0F;

// The parent's resolved size, or the root size when there is none (an unresolved keyword too).
float parent_font_size(const ComputedStyle* parent) {
    if (parent == nullptr) {
        return kRootFontSize;
    }
    if (const auto typed = parent->effective_typed(PropertyId::FontSize)) {
        if (typed->tag == ValueTag::Length && typed->unit == Unit::Px) {
            return typed->as_float();
        }
    }
    return kRootFontSize;
}

} // namespace

LengthDependencies resolve_font_size(ComputedStyle& style, const ComputedStyle* parent,
                                     const LengthContext* context) {
    LengthDependencies used;
    const std::optional<ComputedValue> typed = style.find_typed(PropertyId::FontSize);
    if (!typed) {
        return used;
    }
    if (typed->tag == ValueTag::Length && typed->unit == Unit::Px) {
        return used; // already resolved
    }
    // `em` and `%` are of the parent's size; a bare number is read as px by the consumers, and a
    // keyword (`smaller`, ...) keeps the consumer's default.
    LengthContext basis = context != nullptr ? *context : LengthContext{};
    basis.font_size = parent_font_size(parent);
    std::optional<float> pixels;
    switch (typed->tag) {
    case ValueTag::Length:
        pixels = resolve_length_unit(typed->unit, typed->as_float(), basis, used);
        break;
    case ValueTag::Percent:
        pixels = typed->as_float() * basis.font_size / 100.0F;
        break;
    case ValueTag::Ref:
    case ValueTag::InlineRef: {
        const AggregateValue* aggregate = style.aggregate(PropertyId::FontSize);
        const auto* math = aggregate != nullptr ? std::get_if<LengthMathValue>(aggregate) : nullptr;
        if (math == nullptr) {
            return used;
        }
        pixels = evaluate_length_math(*math, basis, used);
        if (pixels) {
            pixels = std::max(*pixels, 0.0F);
        }
        break;
    }
    default:
        return used;
    }
    if (!pixels && context != nullptr && used.container && !context->has_container) {
        pixels = basis.font_size;
    }
    if (pixels) {
        style.set_typed(PropertyId::FontSize, ComputedValue::px(*pixels));
    }
    return used;
}

} // namespace tessera::ui::style
