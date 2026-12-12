// SPDX-License-Identifier: MIT
//
// xkbcommon wrapper (issue #1075): keymap loading, layout-level keys, typed text, dead keys through
// Compose, modifier state and the repeat flag. Needs libxkbcommon and xkeyboard-config only; no
// compositor and no display.

#include "harness/xkb_test_keymap.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/input.hpp"
#include "tessera/ui/key_code.hpp"
#include "window_wayland_xkb.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <unistd.h>

namespace {

using tessera::hal::detail::XkbKeyboard;
using tessera::hal::detail::XkbTyped;
using tessera::ui::Modifier;

int failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "wayland_xkb: " << message << "\n";
        ++failures;
    }
}

// evdev scancodes
constexpr std::uint32_t kKeyY = 21;
constexpr std::uint32_t kKeyA = 30;
constexpr std::uint32_t kKeyZ = 44;
constexpr std::uint32_t kKeyEqual = 13; // dead acute on the German layout
constexpr std::uint32_t kKeyLeftShift = 42;
constexpr std::uint32_t kKeyEnter = 28;
constexpr std::uint32_t kShiftMask = 1;
constexpr std::uint32_t kControlMask = 4;
constexpr std::uint32_t kLockMask = 2;

bool has(Modifier set, Modifier bit) {
    return (static_cast<int>(set) & static_cast<int>(bit)) != 0;
}

void load(XkbKeyboard& keyboard, const char* layout, const char* variant = "") {
    expect(keyboard.load_from_text(xkb_test::keymap_text(layout, variant)),
           std::string("keymap compiles: ") + layout);
}

bool types(const XkbTyped& typed, std::uint32_t codepoint) {
    return typed.count == 1 && typed.codepoints[0] == codepoint;
}

void check_us() {
    XkbKeyboard keyboard;
    load(keyboard, "us");
    expect(keyboard.loaded(), "us: loaded");
    expect(types(keyboard.type(kKeyA), 'a'), "us: KEY_A types a");
    expect(keyboard.layout_key(kKeyA) == 'A', "us: KEY_A is the logical key A");
    const Modifier shift = keyboard.update_modifiers(kShiftMask, 0, 0, 0);
    expect(has(shift, Modifier::Shift), "us: depressed Shift is the Shift modifier");
    expect(types(keyboard.type(kKeyA), 'A'), "us: Shift+A types A");
    expect(keyboard.layout_key(kKeyA) == 'A', "us: the layout key ignores modifiers");
    const Modifier caps = keyboard.update_modifiers(0, 0, kLockMask, 0);
    expect(has(caps, Modifier::CapsLock) && !has(caps, Modifier::Shift),
           "us: locked Lock is CapsLock, not Shift");
    expect(types(keyboard.type(kKeyA), 'A'), "us: CapsLock types A");
    const Modifier ctrl = keyboard.update_modifiers(kControlMask, 0, 0, 0);
    expect(has(ctrl, Modifier::Control), "us: depressed Control is the Control modifier");
    expect(keyboard.repeats(kKeyA), "us: letters repeat");
    expect(!keyboard.repeats(kKeyLeftShift), "us: Shift does not repeat");
    expect(keyboard.type(kKeyEnter).count == 1 && keyboard.type(kKeyEnter).codepoints[0] == '\r',
           "us: Enter types a carriage return (the seat filters controls)");
}

void check_german_layout() {
    XkbKeyboard keyboard;
    load(keyboard, "de", "nodeadkeys");
    expect(types(keyboard.type(kKeyY), 'z'), "de: the Y position types z");
    expect(keyboard.layout_key(kKeyY) == 'Z', "de: the Y position is the logical key Z");
    expect(types(keyboard.type(kKeyZ), 'y'), "de: the Z position types y");
    expect(keyboard.layout_key(kKeyZ) == 'Y', "de: the Z position is the logical key Y");
}

void check_non_latin_layout() {
    XkbKeyboard keyboard;
    load(keyboard, "ru");
    expect(types(keyboard.type(kKeyA), 0x444), "ru: the A position types U+0444");
    expect(keyboard.layout_key(kKeyA) == tessera::ui::key::kUnknown,
           "ru: a Cyrillic layout key has no ui::KeyCode, so the seat falls back to the scancode");
}

void check_dead_key_compose() {
    // XCOMPOSEFILE is the first place libxkbcommon looks, so the test controls the table.
    const std::string path = "wayland_xkb_compose_" + std::to_string(getpid()) + ".txt";
    {
        std::ofstream compose(path);
        compose << "<dead_acute> <a> : \"\xc3\xa1\" aacute\n"
                << "<dead_acute> <dead_acute> : \"'\" apostrophe\n";
    }
    setenv("XCOMPOSEFILE", path.c_str(), 1);
    XkbKeyboard keyboard;
    load(keyboard, "de");
    expect(keyboard.load_compose_from_environment(), "compose table loads from XCOMPOSEFILE");
    expect(keyboard.type(kKeyEqual).count == 0, "a dead key types nothing by itself");
    expect(types(keyboard.type(kKeyA), 0xE1), "dead acute then a types U+00E1");
    expect(types(keyboard.type(kKeyA), 'a'), "the sequence is over: a types a again");
    expect(keyboard.type(kKeyEqual).count == 0, "a second sequence starts");
    expect(types(keyboard.type(kKeyEqual), '\''), "dead acute twice types an apostrophe");
    expect(keyboard.type(kKeyEqual).count == 0, "third dead key starts again");
    expect(keyboard.type(kKeyZ).count == 0,
           "an unrelated key cancels the sequence and types nothing");
    expect(types(keyboard.type(kKeyZ), 'y'), "and the next key types normally");
    // A modifier press mid-sequence must not cancel it.
    expect(keyboard.type(kKeyEqual).count == 0, "dead key before a modifier");
    (void)keyboard.type(kKeyLeftShift);
    expect(types(keyboard.type(kKeyA), 0xE1),
           "Shift between the dead key and the letter is ignored");
    unsetenv("XCOMPOSEFILE");
    std::remove(path.c_str());
}

void check_bad_keymap_keeps_state() {
    XkbKeyboard keyboard;
    load(keyboard, "us");
    expect(!keyboard.load_from_text("this is not a keymap"), "garbage is rejected");
    expect(!keyboard.load_from_text(""), "empty is rejected");
    expect(!keyboard.load_from_fd(-1, 10), "a bad fd is rejected");
    expect(keyboard.loaded() && types(keyboard.type(kKeyA), 'a'),
           "a rejected keymap leaves the previous one working");
    keyboard.clear();
    expect(!keyboard.loaded() && keyboard.type(kKeyA).count == 0 &&
               keyboard.layout_key(kKeyA) == tessera::ui::key::kUnknown,
           "a cleared keyboard answers nothing");
}

} // namespace

int main() {
    check_us();
    check_german_layout();
    check_non_latin_layout();
    check_dead_key_compose();
    check_bad_keymap_keeps_state();
    if (failures != 0) {
        tessera::testing::err() << "wayland_xkb: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "wayland_xkb: ok\n";
    return 0;
}
