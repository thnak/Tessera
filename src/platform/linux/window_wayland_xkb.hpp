// SPDX-License-Identifier: MIT
//
// xkbcommon keymap, layout-aware keys and typed text for the Wayland backend (issue #1075).
//
// `wl_keyboard.keymap` hands the client the compositor's keymap as an fd. xkbcommon compiles it,
// tracks the modifier/group state the compositor reports, and answers the two questions the
// application needs: which logical key a scancode is on the active layout, and what text it types
// (dead keys and Compose sequences included). libxkbcommon (MIT) is a system library: linked
// dynamically and optional at build time like libwayland-client (ADR-012). Without it this class
// compiles to an inert stub (`loaded()` is always false) and the seat keeps its scancode fallback.
//
// No xkbcommon header is included here, so the seat and the tests need none.

#pragma once

#include "tessera/ui/input.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

struct xkb_context;
struct xkb_keymap;
struct xkb_state;
struct xkb_compose_table;
struct xkb_compose_state;

namespace tessera::hal::detail {

// The code points one key press types. Compose and dead keys can type none (the key was consumed
// into a pending sequence) or, for a handful of sequences, more than one.
struct XkbTyped {
    static constexpr std::size_t kMaxCodepoints = 8;
    std::array<std::uint32_t, kMaxCodepoints> codepoints{};
    std::size_t count = 0;
};

class XkbKeyboard final {
public:
    XkbKeyboard();
    ~XkbKeyboard();

    XkbKeyboard(const XkbKeyboard&) = delete;
    XkbKeyboard& operator=(const XkbKeyboard&) = delete;

    // Compiles the keymap behind `fd` (`size` bytes, the trailing NUL included, as wl_keyboard
    // sends it). The fd stays the caller's to close. A malformed or oversized keymap leaves the
    // previous one in place and returns false.
    bool load_from_fd(int fd, std::uint32_t size);
    bool load_from_text(std::string_view text);

    // Builds the Compose table from the environment's locale ($XCOMPOSEFILE, ~/.XCompose, then the
    // locale's table); false when there is none, in which case dead keys type nothing.
    bool load_compose_from_environment();

    // Drops the keymap, state and Compose sequence in progress (the keyboard went away).
    void clear() noexcept;

    [[nodiscard]] bool loaded() const noexcept {
        return state_ != nullptr;
    }

    // Applies wl_keyboard.modifiers and returns the effective modifiers it describes.
    [[nodiscard]] ui::Modifier update_modifiers(std::uint32_t depressed, std::uint32_t latched,
                                                std::uint32_t locked, std::uint32_t group);

    // The layout-level key of an evdev scancode: the keysym with no modifier applied, mapped like
    // the X11 backend. kUnknown when the layout puts something with no ui::KeyCode there (a
    // Cyrillic letter, an AZERTY digit-row symbol); the caller then falls back to the scancode.
    [[nodiscard]] ui::KeyCode layout_key(std::uint32_t evdev_code) const;

    // The text a press of `evdev_code` types under the current state; advances any Compose
    // sequence, so call it once per physical press.
    [[nodiscard]] XkbTyped type(std::uint32_t evdev_code);

    // False for keys the keymap marks as non-repeating (modifiers, locks).
    [[nodiscard]] bool repeats(std::uint32_t evdev_code) const;

private:
    bool set_keymap(xkb_keymap* keymap) noexcept;

    xkb_context* context_ = nullptr;
    xkb_keymap* keymap_ = nullptr;
    xkb_state* state_ = nullptr;
    xkb_compose_table* compose_table_ = nullptr;
    xkb_compose_state* compose_state_ = nullptr;
};

} // namespace tessera::hal::detail
