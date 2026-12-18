// SPDX-License-Identifier: MIT
//
// What the two halves of Dormancy (dormancy.cpp: the walk; dormancy_shape.cpp: the placeholder
// size and the scroll anchoring) read from a node's computed style.

#pragma once

#include "tessera/ui/style/cascade.hpp"
#include "tessera/ui/style/property_id.hpp"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>

namespace tessera::ui::frame::detail {

enum class Mode : std::uint8_t { Visible, Auto, Hidden };

inline Mode mode_of(const style::ComputedStyle& style) {
    const style::StyleValue value = style.keyword_or_raw(style::PropertyId::ContentVisibility);
    if (!value) {
        return Mode::Visible;
    }
    if (*value == "auto") {
        return Mode::Auto;
    }
    if (*value == "hidden") {
        return Mode::Hidden;
    }
    return Mode::Visible;
}

// The last length of a size value (`auto 40px`, `100px 40px`, `40px`) in px; zero for `none` or
// anything but px.
inline float px_length(std::string_view text) {
    const std::size_t space = text.find_last_of(' ');
    if (space != std::string_view::npos) {
        text = text.substr(space + 1);
    }
    if (text.size() < 3 || text.substr(text.size() - 2) != "px") {
        return 0.0f;
    }
    const std::string number(text.substr(0, text.size() - 2));
    char* end = nullptr;
    const float parsed = std::strtof(number.c_str(), &end);
    return end != number.c_str() && std::isfinite(parsed) && parsed > 0.0f ? parsed : 0.0f;
}

inline float intrinsic_height(const style::ComputedStyle& style) {
    const std::string value = style.value_text(style::PropertyId::ContainIntrinsicSize);
    return value.empty() || value == "none" ? 0.0f : px_length(value);
}

// The row's own fixed `height`, when it declares one in px.
inline float fixed_height(const style::ComputedStyle& style) {
    const std::string value = style.value_text(style::PropertyId::Height);
    return value.empty() ? 0.0f : px_length(value);
}

// The estimate of virtualization-v1 for a row nothing is known about.
constexpr float kEstimatedRowHeight = 32.0f;

} // namespace tessera::ui::frame::detail
