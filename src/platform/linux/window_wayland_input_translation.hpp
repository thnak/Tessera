// SPDX-License-Identifier: MIT
//
// Pure mapping rules for Wayland seat input (issue #155 follow-up, input slice).
//
// This header deliberately includes no Wayland header: evdev button/key codes, the xkb modifier
// mask layout and the wl_pointer axis units are stable protocol values, so the rules are
// unit-testable on every platform without a compositor. The seat translator
// (window_wayland_seat.cpp) calls into these.
//
// These are the fallback rules: they apply when xkbcommon is absent or the compositor sent no
// readable keymap (window_wayland_xkb.hpp). Keys are then identified by their evdev scancode
// (physical position on a QWERTY layout) and modifier masks assume the conventional xkb
// real-modifier bit order every mainstream keymap uses. With a keymap, xkbcommon decides both, and
// key_from_evdev is only the fallback for a layout key that has no ui::KeyCode.

#pragma once

#include "tessera/ui/input.hpp"

#include <cstdint>

namespace tessera::hal::wayland {

// wl_pointer.axis values.
inline constexpr std::uint32_t kAxisVertical = 0;
inline constexpr std::uint32_t kAxisHorizontal = 1;

// One wheel detent as libinput/weston report it in wl_pointer.axis surface-local units.
inline constexpr double kAxisUnitsPerNotch = 10.0;

// Linux input-event-codes.h BTN_* to a normalized button. Unknown codes are PointerButton::Other.
[[nodiscard]] ui::PointerButton button_from_evdev(std::uint32_t code);

// Logical key for an evdev KEY_* scancode (QWERTY position, see the header note); kUnknown when
// unmapped. Letters and digits map to upper-case ASCII like ui/key_code.hpp.
[[nodiscard]] ui::KeyCode key_from_evdev(std::uint32_t code);

// wl_keyboard.modifiers: depressed | latched | locked as an xkb mask in the conventional order
// (Shift, Lock, Control, Mod1=Alt, Mod2=NumLock, Mod4=Super).
[[nodiscard]] ui::Modifier modifiers_from_xkb_mask(std::uint32_t mask);

// A wl_pointer.axis value as wheel notches with the web sign (positive scrolls content down /
// right, which is also Wayland's sign). Smooth-scroll sources yield fractions of a notch.
[[nodiscard]] float notches_from_axis(double value);

} // namespace tessera::hal::wayland
