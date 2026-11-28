// SPDX-License-Identifier: MIT

#include "tessera/ui/key_code.hpp"
#include "window_wayland_xkb.hpp"

#ifdef TESSERA_HAS_XKB
#include "x11_input_translation.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/mman.h>
#include <xkbcommon/xkbcommon-compose.h>
#include <xkbcommon/xkbcommon.h>
#endif

namespace tessera::hal::detail {

#ifdef TESSERA_HAS_XKB
namespace {

// A real keymap is a few hundred KiB; this bounds what a hostile or broken compositor can make the
// client map and compile.
constexpr std::uint32_t kMaxKeymapBytes = 4U << 20;
// evdev scancodes and xkb keycodes differ by a constant offset.
constexpr std::uint32_t kEvdevToXkb = 8;

XkbTyped decode(std::string_view utf8) {
    XkbTyped typed;
    std::size_t position = 0;
    while (position < utf8.size() && typed.count < XkbTyped::kMaxCodepoints) {
        typed.codepoints[typed.count++] = x11::next_utf8_codepoint(utf8, position);
    }
    return typed;
}

const char* locale_from_environment() {
    for (const char* name : {"LC_ALL", "LC_CTYPE", "LANG"}) {
        const char* value = std::getenv(name);
        if (value != nullptr && *value != '\0') {
            return value;
        }
    }
    return "C";
}

// Shift/Control/Caps/Meta/Alt/Super/Hyper, the ISO level and group shifts, Mode_switch and
// Num_Lock: keysyms that neither start nor cancel a Compose sequence. (libxkbcommon's own
// xkb_keysym_is_modifier is newer than the versions this supports.)
bool is_modifier_keysym(xkb_keysym_t symbol) {
    return (symbol >= 0xFFE1 && symbol <= 0xFFEE) || (symbol >= 0xFE01 && symbol <= 0xFE13) ||
           symbol == 0xFF7E || symbol == 0xFF7F;
}

bool mod_active(xkb_state* state, const char* name) {
    return xkb_state_mod_name_is_active(state, name, XKB_STATE_MODS_EFFECTIVE) > 0;
}

} // namespace

XkbKeyboard::XkbKeyboard()
    : context_(xkb_context_new(XKB_CONTEXT_NO_FLAGS)) {}

XkbKeyboard::~XkbKeyboard() {
    clear();
    if (context_ != nullptr) {
        xkb_context_unref(context_);
    }
}

void XkbKeyboard::clear() noexcept {
    if (compose_state_ != nullptr) {
        xkb_compose_state_unref(compose_state_);
        compose_state_ = nullptr;
    }
    if (compose_table_ != nullptr) {
        xkb_compose_table_unref(compose_table_);
        compose_table_ = nullptr;
    }
    if (state_ != nullptr) {
        xkb_state_unref(state_);
        state_ = nullptr;
    }
    if (keymap_ != nullptr) {
        xkb_keymap_unref(keymap_);
        keymap_ = nullptr;
    }
}

bool XkbKeyboard::set_keymap(xkb_keymap* keymap) noexcept {
    if (keymap == nullptr) {
        return false;
    }
    xkb_state* state = xkb_state_new(keymap);
    if (state == nullptr) {
        xkb_keymap_unref(keymap);
        return false;
    }
    if (state_ != nullptr) {
        xkb_state_unref(state_);
    }
    if (keymap_ != nullptr) {
        xkb_keymap_unref(keymap_);
    }
    keymap_ = keymap;
    state_ = state;
    return true;
}

bool XkbKeyboard::load_from_text(std::string_view text) {
    if (context_ == nullptr || text.empty() || text.size() > kMaxKeymapBytes) {
        return false;
    }
    const std::string owned(text); // xkbcommon wants a NUL-terminated string
    return set_keymap(xkb_keymap_new_from_string(context_, owned.c_str(), XKB_KEYMAP_FORMAT_TEXT_V1,
                                                 XKB_KEYMAP_COMPILE_NO_FLAGS));
}

bool XkbKeyboard::load_from_fd(int fd, std::uint32_t size) {
    if (fd < 0 || size == 0 || size > kMaxKeymapBytes) {
        return false;
    }
    void* mapped = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
    if (mapped == MAP_FAILED) {
        return false;
    }
    // The text is NUL-terminated inside `size`; strnlen bounds a keymap that is not.
    const char* chars = static_cast<const char*>(mapped);
    const bool ok = load_from_text(std::string_view(chars, strnlen(chars, size)));
    munmap(mapped, size);
    return ok;
}

bool XkbKeyboard::load_compose_from_environment() {
    if (context_ == nullptr) {
        return false;
    }
    if (compose_state_ != nullptr) {
        xkb_compose_state_unref(compose_state_);
        compose_state_ = nullptr;
    }
    if (compose_table_ != nullptr) {
        xkb_compose_table_unref(compose_table_);
    }
    compose_table_ = xkb_compose_table_new_from_locale(context_, locale_from_environment(),
                                                       XKB_COMPOSE_COMPILE_NO_FLAGS);
    if (compose_table_ == nullptr) {
        return false;
    }
    compose_state_ = xkb_compose_state_new(compose_table_, XKB_COMPOSE_STATE_NO_FLAGS);
    return compose_state_ != nullptr;
}

ui::Modifier XkbKeyboard::update_modifiers(std::uint32_t depressed, std::uint32_t latched,
                                           std::uint32_t locked, std::uint32_t group) {
    if (state_ == nullptr) {
        return ui::Modifier::None;
    }
    xkb_state_update_mask(state_, depressed, latched, locked, 0, 0, group);
    ui::Modifier modifiers = ui::Modifier::None;
    if (mod_active(state_, XKB_MOD_NAME_SHIFT)) {
        modifiers = modifiers | ui::Modifier::Shift;
    }
    if (mod_active(state_, XKB_MOD_NAME_CAPS)) {
        modifiers = modifiers | ui::Modifier::CapsLock;
    }
    if (mod_active(state_, XKB_MOD_NAME_CTRL)) {
        modifiers = modifiers | ui::Modifier::Control;
    }
    if (mod_active(state_, XKB_MOD_NAME_ALT)) {
        modifiers = modifiers | ui::Modifier::Alt;
    }
    if (mod_active(state_, XKB_MOD_NAME_NUM)) {
        modifiers = modifiers | ui::Modifier::NumLock;
    }
    if (mod_active(state_, XKB_MOD_NAME_LOGO)) {
        modifiers = modifiers | ui::Modifier::Meta;
    }
    return modifiers;
}

ui::KeyCode XkbKeyboard::layout_key(std::uint32_t evdev_code) const {
    if (state_ == nullptr) {
        return ui::key::kUnknown;
    }
    const xkb_keycode_t keycode = evdev_code + kEvdevToXkb;
    const xkb_layout_index_t layout = xkb_state_key_get_layout(state_, keycode);
    if (layout == XKB_LAYOUT_INVALID) {
        return ui::key::kUnknown;
    }
    const xkb_keysym_t* symbols = nullptr;
    if (xkb_keymap_key_get_syms_by_level(keymap_, keycode, layout, 0, &symbols) < 1) {
        return ui::key::kUnknown;
    }
    return x11::logical_key_from_keysym(symbols[0]);
}

XkbTyped XkbKeyboard::type(std::uint32_t evdev_code) {
    if (state_ == nullptr) {
        return {};
    }
    const xkb_keycode_t keycode = evdev_code + kEvdevToXkb;
    if (compose_state_ != nullptr) {
        const xkb_keysym_t symbol = xkb_state_key_get_one_sym(state_, keycode);
        // Pure modifier keys neither start nor cancel a sequence.
        if (symbol != XKB_KEY_NoSymbol && !is_modifier_keysym(symbol) &&
            xkb_compose_state_feed(compose_state_, symbol) == XKB_COMPOSE_FEED_ACCEPTED) {
            switch (xkb_compose_state_get_status(compose_state_)) {
            case XKB_COMPOSE_COMPOSING:
                return {}; // a dead key or a prefix: wait for the rest of the sequence
            case XKB_COMPOSE_COMPOSED: {
                char composed[64];
                const int length =
                    xkb_compose_state_get_utf8(compose_state_, composed, sizeof(composed));
                xkb_compose_state_reset(compose_state_);
                return length > 0
                           ? decode(std::string_view(
                                 composed, std::min<std::size_t>(length, sizeof(composed) - 1)))
                           : XkbTyped{};
            }
            case XKB_COMPOSE_CANCELLED:
                xkb_compose_state_reset(compose_state_);
                return {}; // the sequence is abandoned; the key that broke it types nothing
            case XKB_COMPOSE_NOTHING:
                break;
            }
        }
    }
    char buffer[64];
    const int length = xkb_state_key_get_utf8(state_, keycode, buffer, sizeof(buffer));
    if (length <= 0) {
        return {};
    }
    return decode(std::string_view(buffer, std::min<std::size_t>(length, sizeof(buffer) - 1)));
}

bool XkbKeyboard::repeats(std::uint32_t evdev_code) const {
    return keymap_ != nullptr && xkb_keymap_key_repeats(keymap_, evdev_code + kEvdevToXkb) != 0;
}

#else // no TESSERA_HAS_XKB: inert stub, the seat keeps its scancode fallback.

XkbKeyboard::XkbKeyboard() = default;
XkbKeyboard::~XkbKeyboard() = default;
void XkbKeyboard::clear() noexcept {}
bool XkbKeyboard::set_keymap(xkb_keymap*) noexcept {
    return false;
}
bool XkbKeyboard::load_from_fd(int, std::uint32_t) {
    return false;
}
bool XkbKeyboard::load_from_text(std::string_view) {
    return false;
}
bool XkbKeyboard::load_compose_from_environment() {
    return false;
}
ui::Modifier XkbKeyboard::update_modifiers(std::uint32_t, std::uint32_t, std::uint32_t,
                                           std::uint32_t) {
    return ui::Modifier::None;
}
ui::KeyCode XkbKeyboard::layout_key(std::uint32_t) const {
    return ui::key::kUnknown;
}
XkbTyped XkbKeyboard::type(std::uint32_t) {
    return {};
}
bool XkbKeyboard::repeats(std::uint32_t) const {
    return false;
}

#endif

} // namespace tessera::hal::detail
