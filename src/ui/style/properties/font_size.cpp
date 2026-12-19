// SPDX-License-Identifier: MIT
//
// Computed-value-time resolution of `font-size` to px (issue #608). ADR-085 slice 7f: reads and
// writes the typed delta only, so no text parser runs when a style is computed.

#include "tessera/ui/style/properties/cascade.hpp"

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

void resolve_font_size(ComputedStyle& style, const ComputedStyle* parent) {
    const std::optional<ComputedValue> typed = style.find_typed(PropertyId::FontSize);
    if (!typed) {
        return;
    }
    const float number = typed->as_float();
    float pixels = 0.0F;
    bool convert = false;
    switch (typed->tag) {
    case ValueTag::Length:
        switch (typed->unit) {
        case Unit::Px:
            return; // already resolved
        case Unit::Em:
            pixels = number * parent_font_size(parent);
            convert = true;
            break;
        case Unit::Rem:
            pixels = number * kRootFontSize;
            convert = true;
            break;
        case Unit::Pt:
            pixels = number * 4.0F / 3.0F;
            convert = true;
            break;
        default:
            return; // viewport/container units resolve in layout, not against the font size
        }
        break;
    case ValueTag::Percent:
        pixels = number * parent_font_size(parent) / 100.0F;
        convert = true;
        break;
    case ValueTag::Number:
        return; // a bare number the consumers read as px
    default:
        return; // keyword (`normal`, `smaller`, ...) keeps the root/consumer default
    }
    if (!convert) {
        return;
    }
    style.set_typed(PropertyId::FontSize, ComputedValue::px(pixels));
}

} // namespace tessera::ui::style
