// SPDX-License-Identifier: MIT
//
// Pure X11 input mapping rules (keysym, button, modifier state): platform independent, no display.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/key_code.hpp"
#include "x11_input_translation.hpp"

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace {

namespace x11 = tessera::hal::x11;
namespace ui = tessera::ui;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "x11_input_translation: " << message << "\n";
    }
    return condition;
}

bool modifiers() {
    const ui::Modifier all =
        x11::modifiers_from_state(x11::kShiftMask | x11::kControlMask | x11::kMod1Mask |
                                  x11::kMod4Mask | x11::kLockMask | x11::kMod2Mask);
    return expect(x11::modifiers_from_state(0) == ui::Modifier::None, "no state is no modifiers") &&
           expect(ui::has_modifier(all, ui::Modifier::Shift) &&
                      ui::has_modifier(all, ui::Modifier::Control) &&
                      ui::has_modifier(all, ui::Modifier::Alt) &&
                      ui::has_modifier(all, ui::Modifier::Meta) &&
                      ui::has_modifier(all, ui::Modifier::CapsLock) &&
                      ui::has_modifier(all, ui::Modifier::NumLock),
                  "every state bit maps to its modifier") &&
           expect(x11::modifiers_from_state(x11::kMod1Mask) == ui::Modifier::Alt,
                  "Mod1 is Alt alone");
}

bool logical_keys() {
    return expect(x11::logical_key_from_keysym('a') == 'A',
                  "lower-case letter is upper-case key") &&
           expect(x11::logical_key_from_keysym('Z') == 'Z', "upper-case letter is unchanged") &&
           expect(x11::logical_key_from_keysym('7') == '7', "digit maps to itself") &&
           expect(x11::logical_key_from_keysym(0xFFB3) == '3', "keypad digit maps to the digit") &&
           expect(x11::logical_key_from_keysym(0xFF08) == ui::key::kBackspace, "BackSpace") &&
           expect(x11::logical_key_from_keysym(0xFF0D) == ui::key::kEnter, "Return") &&
           expect(x11::logical_key_from_keysym(0xFF8D) == ui::key::kEnter, "keypad Enter") &&
           expect(x11::logical_key_from_keysym(0x20) == ui::key::kSpace, "space") &&
           expect(x11::logical_key_from_keysym(0xFFFF) == ui::key::kDelete, "Delete") &&
           expect(x11::logical_key_from_keysym(0xFF51) == ui::key::kArrowLeft, "Left") &&
           expect(x11::logical_key_from_keysym(0xFF54) == ui::key::kArrowDown, "Down") &&
           expect(x11::logical_key_from_keysym(0xFF55) == ui::key::kPageUp, "Prior is PageUp") &&
           expect(x11::logical_key_from_keysym(0xFFBE) == ui::key::kF1, "F1") &&
           expect(x11::logical_key_from_keysym(0xFFC9) == ui::key::kF1 + 11, "F12") &&
           expect(x11::logical_key_from_keysym(0xFFE2) == ui::key::kShift, "right Shift") &&
           expect(x11::logical_key_from_keysym(0xFFEC) == ui::key::kMeta, "right Super is Meta") &&
           expect(x11::logical_key_from_keysym(0xFFE5) == ui::key::kCapsLock, "Caps_Lock") &&
           expect(x11::logical_key_from_keysym(0x1000041) == ui::key::kUnknown,
                  "Unicode keysym has no logical key") &&
           expect(x11::logical_key_from_keysym(0) == ui::key::kUnknown, "NoSymbol is unknown");
}

bool codepoints() {
    return expect(x11::codepoint_from_keysym('a') == 'a', "ASCII types itself") &&
           expect(x11::codepoint_from_keysym(0x20) == 0x20, "space types a space") &&
           expect(x11::codepoint_from_keysym(0xE9) == 0xE9, "Latin-1 types itself") &&
           expect(x11::codepoint_from_keysym(0xFFB5) == '5', "keypad digit types the digit") &&
           expect(x11::codepoint_from_keysym(0x1000000 + 0x1EA1) == 0x1EA1,
                  "Unicode keysym carries its scalar") &&
           expect(x11::codepoint_from_keysym(0x1000000 + 0x1F600) == 0x1F600,
                  "supplementary Unicode keysym") &&
           expect(x11::codepoint_from_keysym(0x1000000 + 0xD800) == 0, "surrogate types nothing") &&
           expect(x11::codepoint_from_keysym(0x1110000) == 0, "beyond Unicode types nothing") &&
           expect(x11::codepoint_from_keysym(0xFF08) == 0, "BackSpace types nothing") &&
           expect(x11::codepoint_from_keysym(0xFF51) == 0, "arrows type nothing") &&
           expect(x11::codepoint_from_keysym(0x7F) == 0, "DEL types nothing");
}

bool buttons() {
    const x11::ButtonAction left = x11::button_action(1);
    const x11::ButtonAction up = x11::button_action(4);
    const x11::ButtonAction down = x11::button_action(5);
    const x11::ButtonAction wheel_left = x11::button_action(6);
    const x11::ButtonAction wheel_right = x11::button_action(7);
    return expect(left.kind == x11::ButtonAction::Kind::Button &&
                      left.button == ui::PointerButton::Left,
                  "button 1 is Left") &&
           expect(x11::button_action(2).button == ui::PointerButton::Middle,
                  "button 2 is Middle") &&
           expect(x11::button_action(3).button == ui::PointerButton::Right, "button 3 is Right") &&
           expect(x11::button_action(8).button == ui::PointerButton::Back, "button 8 is Back") &&
           expect(x11::button_action(9).button == ui::PointerButton::Forward,
                  "button 9 is Forward") &&
           expect(up.kind == x11::ButtonAction::Kind::Wheel && up.dy < 0.0F && up.dx == 0.0F,
                  "button 4 scrolls up (negative web dy)") &&
           expect(down.kind == x11::ButtonAction::Kind::Wheel && down.dy > 0.0F,
                  "button 5 scrolls down (positive web dy)") &&
           expect(wheel_left.dx < 0.0F && wheel_left.dy == 0.0F, "button 6 scrolls left") &&
           expect(wheel_right.dx > 0.0F, "button 7 scrolls right") &&
           expect(x11::button_action(0).kind == x11::ButtonAction::Kind::Ignored &&
                      x11::button_action(42).kind == x11::ButtonAction::Kind::Ignored,
                  "unknown buttons are ignored");
}

// What an input method commits arrives as UTF-8; malformed bytes must become U+FFFD one byte at a
// time and never stall or read past the end.
std::vector<std::uint32_t> decode(std::string_view text) {
    std::vector<std::uint32_t> codepoints;
    std::size_t position = 0;
    while (position < text.size()) {
        const std::size_t before = position;
        codepoints.push_back(x11::next_utf8_codepoint(text, position));
        if (position <= before || position > text.size()) {
            codepoints.push_back(0xDEAD); // no progress or overrun: fail the comparison
            break;
        }
    }
    return codepoints;
}

bool utf8() {
    using Codepoints = std::vector<std::uint32_t>;
    return expect(decode("a") == Codepoints{'a'}, "ASCII") &&
           expect(decode("\303\251") == Codepoints{0xE9}, "two-byte sequence") &&
           expect(decode("\341\272\277") == Codepoints{0x1EBF}, "Vietnamese e circumflex acute") &&
           expect(decode("\360\237\230\200") == Codepoints{0x1F600}, "four-byte sequence") &&
           expect(decode("a\303\251\341\272\277") == Codepoints{'a', 0xE9, 0x1EBF},
                  "a run of mixed lengths") &&
           expect(decode("\200") == Codepoints{0xFFFD}, "stray continuation byte") &&
           expect(decode("\303") == Codepoints{0xFFFD}, "truncated two-byte sequence") &&
           expect(decode("\341\272") == Codepoints{0xFFFD, 0xFFFD},
                  "truncated three-byte sequence") &&
           expect(decode("\300\200") == Codepoints{0xFFFD, 0xFFFD}, "overlong encoding") &&
           expect(decode("\355\240\200") == Codepoints{0xFFFD, 0xFFFD, 0xFFFD}, "surrogate") &&
           expect(decode("\364\220\200\200") == Codepoints{0xFFFD, 0xFFFD, 0xFFFD, 0xFFFD},
                  "above U+10FFFF") &&
           expect(decode("\377") == Codepoints{0xFFFD}, "byte that is never valid") &&
           expect(decode("\303a") == Codepoints{0xFFFD, 'a'},
                  "bad continuation keeps the next byte") &&
           expect(decode("").empty(), "empty text");
}

} // namespace

int main() {
    if (!modifiers()) {
        return 1;
    }
    if (!logical_keys()) {
        return 2;
    }
    if (!codepoints()) {
        return 3;
    }
    if (!buttons()) {
        return 4;
    }
    if (!utf8()) {
        return 5;
    }
    tessera::testing::out() << "x11_input_translation: ok\n";
    return 0;
}
