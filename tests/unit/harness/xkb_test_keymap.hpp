// SPDX-License-Identifier: MIT
//
// Compiles a named xkb layout (rules "evdev", needs xkeyboard-config) and returns its keymap text,
// the same string a compositor would send over wl_keyboard.keymap. Only included by tests built
// with libxkbcommon.

#pragma once

#include <cstdlib>
#include <string>
#include <xkbcommon/xkbcommon.h>

namespace xkb_test {

inline std::string keymap_text(const char* layout, const char* variant = "") {
    xkb_context* context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    xkb_rule_names names{};
    names.rules = "evdev";
    names.model = "pc105";
    names.layout = layout;
    names.variant = variant;
    xkb_keymap* keymap = xkb_keymap_new_from_names(context, &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
    std::string text;
    if (keymap != nullptr) {
        char* raw = xkb_keymap_get_as_string(keymap, XKB_KEYMAP_FORMAT_TEXT_V1);
        if (raw != nullptr) {
            text = raw;
            std::free(raw);
        }
        xkb_keymap_unref(keymap);
    }
    xkb_context_unref(context);
    return text;
}

} // namespace xkb_test
