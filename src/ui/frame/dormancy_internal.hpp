// SPDX-License-Identifier: MIT
//
// What the two halves of Dormancy (dormancy.cpp: the walk; dormancy_shape.cpp: the placeholder
// size and the scroll anchoring) read from a node's computed style.

#pragma once

#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/property_id.hpp"
#include "tessera/foundation/value/style_value.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <string_view>
#include <system_error>

namespace tessera::ui::frame::detail {

enum class Mode : std::uint8_t { Visible, Auto, Hidden };

inline Mode mode_of(const style::ComputedStyle& style) {
    const style::StyleValue value = style.keyword_or_raw(style::PropertyId::ContentVisibility);
    if (!value) {
        return Mode::Visible;
    }
    if (style::keyword_equals(*value, "auto")) {
        return Mode::Auto;
    }
    if (style::keyword_equals(*value, "hidden")) {
        return Mode::Hidden;
    }
    return Mode::Visible;
}

// The last length of a size value (`auto 40px`, `100px 40px`, `40px`) in px; zero for `none` or
// anything but px. Allocation-free: the number parses from the view.
inline float px_length(std::string_view text) {
    text = tessera::detail::trim(text);
    const std::size_t space = text.find_last_of(" \t\r\n\f");
    if (space != std::string_view::npos) {
        text = text.substr(space + 1);
    }
    if (text.size() < 3 || !text.ends_with("px")) {
        return 0.0f;
    }
    const std::string_view number = text.substr(0, text.size() - 2);
    float parsed = 0.0f;
    const auto result = std::from_chars(number.data(), number.data() + number.size(), parsed);
    return result.ec == std::errc{} && result.ptr == number.data() + number.size() &&
                   std::isfinite(parsed) && parsed > 0.0f
               ? parsed
               : 0.0f;
}

inline float intrinsic_height(const style::ComputedStyle& style) {
    if (const auto typed = style.effective_typed(style::PropertyId::ContainIntrinsicSize)) {
        if (typed->tag == style::ValueTag::Length && typed->unit == style::Unit::Px) {
            const float value = typed->as_float();
            return std::isfinite(value) && value > 0.0f ? value : 0.0f;
        }
        // `none` and any typed non-px value have no intrinsic px height.
        return 0.0f;
    }
    const style::StyleValue value = style.find(style::PropertyId::ContainIntrinsicSize);
    return value == nullptr ? 0.0f : px_length(*value);
}

// The row's own fixed `height`, when it declares one in px.
inline float fixed_height(const style::ComputedStyle& style) {
    if (const auto typed = style.effective_typed(style::PropertyId::Height)) {
        if (typed->tag == style::ValueTag::Length && typed->unit == style::Unit::Px) {
            const float value = typed->as_float();
            return std::isfinite(value) && value > 0.0f ? value : 0.0f;
        }
        if (typed->tag == style::ValueTag::Keyword ||
            typed->tag == style::ValueTag::InlineKeyword || typed->tag == style::ValueTag::Number ||
            typed->tag == style::ValueTag::Percent) {
            return 0.0f;
        }
        return 0.0f;
    }
    const style::StyleValue value = style.find(style::PropertyId::Height);
    return value == nullptr ? 0.0f : px_length(*value);
}

// The estimate of virtualization-v1 for a row nothing is known about.
constexpr float kEstimatedRowHeight = 32.0f;

} // namespace tessera::ui::frame::detail
