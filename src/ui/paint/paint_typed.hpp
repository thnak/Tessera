// SPDX-License-Identifier: MIT
//
// Typed scalar readers shared by the paint property helpers (ADR-085 slice 4). Internal.

#pragma once

#include "tessera/ui/style/computed/computed_style.hpp"

#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>

namespace tessera::ui::paint::detail {

// Typed scalar reads: the value was parsed at prepare and carried in the style's typed delta, or
// comes from the registry's typed initial. Returning nullopt leaves the text path for holes and
// hand-built styles.
inline std::optional<float> typed_px_length(const style::ComputedStyle& style,
                                            style::PropertyId id) {
    const auto value = style.effective_typed(id);
    if (!value) {
        return std::nullopt;
    }
    if (value->tag == style::ValueTag::Length && value->unit == style::Unit::Px) {
        const float px = value->as_float();
        return std::isfinite(px) && px >= 0.0f ? std::optional<float>{px} : std::nullopt;
    }
    if (value->tag == style::ValueTag::Number) {
        const float number = value->as_float();
        return std::isfinite(number) && number >= 0.0f ? std::optional<float>{number}
                                                       : std::nullopt;
    }
    return std::nullopt;
}

// A px length or a bare number, either sign. `stroke-dashoffset` accepts a negative offset; the
// scalar interpolator treats both tags as compatible px lengths.
inline std::optional<float> typed_px_length_or_number(const style::ComputedStyle& style,
                                                      style::PropertyId id) {
    const auto value = style.effective_typed(id);
    if (!value) {
        return std::nullopt;
    }
    if ((value->tag == style::ValueTag::Length && value->unit == style::Unit::Px) ||
        value->tag == style::ValueTag::Number) {
        const float number = value->as_float();
        return std::isfinite(number) ? std::optional<float>{number} : std::nullopt;
    }
    return std::nullopt;
}

inline std::optional<float> typed_number(const style::ComputedStyle& style, style::PropertyId id) {
    const auto value = style.effective_typed(id);
    if (!value) {
        return std::nullopt;
    }
    if (value->tag == style::ValueTag::Number) {
        return value->as_float();
    }
    if (value->tag == style::ValueTag::Integer) {
        return static_cast<float>(static_cast<std::int32_t>(value->payload));
    }
    return std::nullopt;
}

// A keyword's typed spelling is the lower-case table text, so it compares allocation-free without
// lower/trim. Empty means the property has no typed keyword (raw/hole/hand-built); callers fall
// back to the text path.
inline std::string_view typed_keyword(const style::ComputedStyle& style, style::PropertyId id) {
    return style.typed_keyword(id);
}

// Whether the style's own delta declares `id` (raw or typed), with no name normalisation or
// allocation. Registry defaults live outside the delta, matching `ComputedStyle::contains`.
inline bool declares_property(const style::ComputedStyle& style, style::PropertyId id) {
    if (id == style::PropertyId::Count) {
        return false;
    }
    const std::string_view name = style::property_name(id);
    for (const auto& entry : style.raw_delta()) {
        if (entry.first == name) {
            return true;
        }
    }
    for (const style::ComputedValue& entry : style.typed_delta()) {
        if (entry.id == id) {
            return true;
        }
    }
    return false;
}

} // namespace tessera::ui::paint::detail
