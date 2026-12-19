// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <string_view>

// CSS `touch-action` (stylesheet-v1 section 11, Pointer Events 3 section 4): the pan and zoom
// directions a browser-style default may perform on a pointer gesture that starts on the element.
// The computed value is a set of allowed directions, so one `uint8_t` bitmask holds it and a walk
// up the ancestor chain intersects the sets (an element cannot re-enable a behaviour an ancestor
// disallowed, which is the spec's effective touch-action).
//
// Direction bits name the direction the pointer moves, which is the direction of the pan the user
// asks for: `PanRight` is a rightward drag (content follows the pointer). `PanX` means both
// horizontal directions, `PanY` both vertical. `manipulation` is the combination pan-x pan-y (the
// double-tap-zoom suppression CSS also folds in has no Tessera consumer, so no bit represents it).
namespace tessera::ui::style {

enum class TouchAction : std::uint8_t {
    None = 0,
    PanX = 1u << 0,
    PanY = 1u << 1,
    PanLeft = 1u << 2,
    PanRight = 1u << 3,
    PanUp = 1u << 4,
    PanDown = 1u << 5,
    PinchZoom = 1u << 6,
};

constexpr TouchAction operator|(TouchAction lhs, TouchAction rhs) noexcept {
    return static_cast<TouchAction>(static_cast<std::uint8_t>(lhs) |
                                    static_cast<std::uint8_t>(rhs));
}

constexpr TouchAction operator&(TouchAction lhs, TouchAction rhs) noexcept {
    return static_cast<TouchAction>(static_cast<std::uint8_t>(lhs) &
                                    static_cast<std::uint8_t>(rhs));
}

// `auto`: every direction and pinch-zoom are permitted.
inline constexpr TouchAction kTouchActionAuto =
    TouchAction::PanX | TouchAction::PanY | TouchAction::PanLeft | TouchAction::PanRight |
    TouchAction::PanUp | TouchAction::PanDown | TouchAction::PinchZoom;
inline constexpr TouchAction kTouchActionManipulation = TouchAction::PanX | TouchAction::PanY;

[[nodiscard]] constexpr bool touch_action_allows(TouchAction mask, TouchAction bit) noexcept {
    return (mask & bit) != TouchAction::None;
}

// True when a horizontal pan in `rightward` direction may scroll. `PanX` permits both directions;
// a single `PanLeft`/`PanRight` only its own.
[[nodiscard]] constexpr bool touch_action_allows_horizontal(TouchAction mask,
                                                            bool rightward) noexcept {
    return touch_action_allows(mask, TouchAction::PanX) ||
           touch_action_allows(mask, rightward ? TouchAction::PanRight : TouchAction::PanLeft);
}

// The vertical counterpart: `downward` is a drag toward the bottom edge.
[[nodiscard]] constexpr bool touch_action_allows_vertical(TouchAction mask,
                                                          bool downward) noexcept {
    return touch_action_allows(mask, TouchAction::PanY) ||
           touch_action_allows(mask, downward ? TouchAction::PanDown : TouchAction::PanUp);
}

[[nodiscard]] constexpr bool touch_action_allows_pinch(TouchAction mask) noexcept {
    return touch_action_allows(mask, TouchAction::PinchZoom);
}

// Parses a computed `touch-action` value (case-insensitive, trimmed) into its mask. `auto`, `none`
// and `manipulation` map to their aliases; a space-separated combination ORs its keywords.
// Anything unrecognised resolves to `auto`, the CSS initial value, so V1 never blocks a gesture for
// a form it did not implement (the declaration validator reports such a form at parse time).
[[nodiscard]] TouchAction parse_touch_action(std::string_view value);

} // namespace tessera::ui::style
