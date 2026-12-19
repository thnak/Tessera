// SPDX-License-Identifier: MIT

#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/layout/touch_action.hpp"

#include <string>

namespace tessera::ui::style {
namespace {

// One keyword of the grammar. The caller lower-cases and trims the value once, so a token is a
// plain view into it.
TouchAction token_action(std::string_view token) noexcept {
    if (token == "pan-x") {
        return TouchAction::PanX;
    }
    if (token == "pan-y") {
        return TouchAction::PanY;
    }
    if (token == "pan-left") {
        return TouchAction::PanLeft;
    }
    if (token == "pan-right") {
        return TouchAction::PanRight;
    }
    if (token == "pan-up") {
        return TouchAction::PanUp;
    }
    if (token == "pan-down") {
        return TouchAction::PanDown;
    }
    if (token == "pinch-zoom") {
        return TouchAction::PinchZoom;
    }
    return TouchAction::None;
}

} // namespace

TouchAction parse_touch_action(std::string_view value) {
    const std::string normalized = tessera::detail::lower(tessera::detail::trim(value));
    if (normalized.empty() || normalized == "auto") {
        return kTouchActionAuto;
    }
    if (normalized == "none") {
        return TouchAction::None;
    }
    if (normalized == "manipulation") {
        return kTouchActionManipulation;
    }
    TouchAction mask = TouchAction::None;
    std::size_t pos = 0;
    while (pos < normalized.size()) {
        while (pos < normalized.size() && tessera::detail::is_css_whitespace(normalized[pos])) {
            ++pos;
        }
        const std::size_t start = pos;
        while (pos < normalized.size() && !tessera::detail::is_css_whitespace(normalized[pos])) {
            ++pos;
        }
        if (start != pos) {
            mask = mask | token_action(std::string_view(normalized).substr(start, pos - start));
        }
    }
    // No recognised keyword: fall back to the initial value rather than to `none`, which would
    // silently block every pan.
    return mask == TouchAction::None ? kTouchActionAuto : mask;
}

} // namespace tessera::ui::style
