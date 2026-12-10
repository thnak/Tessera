// SPDX-License-Identifier: MIT
//
// Pure Wayland seat input rules: evdev button/key codes, the xkb modifier mask and the axis unit.
// No compositor or Wayland header, so this runs on every platform.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/key_code.hpp"
#include "window_wayland_input_translation.hpp"

#include <cmath>

namespace {

namespace wl = tessera::hal::wayland;
namespace ui = tessera::ui;

int failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "wayland_input_translation: " << message << "\n";
        ++failures;
    }
}

bool has(ui::Modifier set, ui::Modifier bit) {
    return (static_cast<unsigned>(set) & static_cast<unsigned>(bit)) != 0;
}

} // namespace

int main() {
    expect(wl::button_from_evdev(0x110) == ui::PointerButton::Left, "BTN_LEFT");
    expect(wl::button_from_evdev(0x111) == ui::PointerButton::Right, "BTN_RIGHT");
    expect(wl::button_from_evdev(0x112) == ui::PointerButton::Middle, "BTN_MIDDLE");
    expect(wl::button_from_evdev(0x113) == ui::PointerButton::Back, "BTN_SIDE is Back");
    expect(wl::button_from_evdev(0x116) == ui::PointerButton::Back, "BTN_BACK");
    expect(wl::button_from_evdev(0x114) == ui::PointerButton::Forward, "BTN_EXTRA is Forward");
    expect(wl::button_from_evdev(0x115) == ui::PointerButton::Forward, "BTN_FORWARD");
    expect(wl::button_from_evdev(0x120) == ui::PointerButton::Other, "unknown button is Other");

    expect(wl::key_from_evdev(30) == 'A', "KEY_A");
    expect(wl::key_from_evdev(44) == 'Z', "KEY_Z");
    expect(wl::key_from_evdev(2) == '1', "KEY_1");
    expect(wl::key_from_evdev(11) == '0', "KEY_0");
    expect(wl::key_from_evdev(1) == ui::key::kEscape, "KEY_ESC");
    expect(wl::key_from_evdev(28) == ui::key::kEnter, "KEY_ENTER");
    expect(wl::key_from_evdev(96) == ui::key::kEnter, "KEY_KPENTER");
    expect(wl::key_from_evdev(57) == ui::key::kSpace, "KEY_SPACE");
    expect(wl::key_from_evdev(105) == ui::key::kArrowLeft, "KEY_LEFT");
    expect(wl::key_from_evdev(108) == ui::key::kArrowDown, "KEY_DOWN");
    expect(wl::key_from_evdev(59) == ui::key::kF1, "KEY_F1");
    expect(wl::key_from_evdev(68) == ui::key::kF1 + 9, "KEY_F10");
    expect(wl::key_from_evdev(87) == ui::key::kF1 + 10, "KEY_F11");
    expect(wl::key_from_evdev(88) == ui::key::kF1 + 11, "KEY_F12");
    expect(wl::key_from_evdev(125) == ui::key::kMeta, "KEY_LEFTMETA");
    expect(wl::key_from_evdev(0x2ff) == ui::key::kUnknown, "unmapped key");

    expect(wl::modifiers_from_xkb_mask(0) == ui::Modifier::None, "empty mask");
    const ui::Modifier all = wl::modifiers_from_xkb_mask(1U | 2U | 4U | 8U | 16U | 64U);
    expect(has(all, ui::Modifier::Shift) && has(all, ui::Modifier::CapsLock) &&
               has(all, ui::Modifier::Control) && has(all, ui::Modifier::Alt) &&
               has(all, ui::Modifier::NumLock) && has(all, ui::Modifier::Meta),
           "every conventional modifier bit maps");
    expect(wl::modifiers_from_xkb_mask(1U << 7) == ui::Modifier::None, "Mod5 is not mapped");

    expect(std::fabs(wl::notches_from_axis(10.0) - 1.0F) < 1e-6F, "one notch is ten units");
    expect(std::fabs(wl::notches_from_axis(-2.5) + 0.25F) < 1e-6F, "smooth scroll is fractional");

    if (failures == 0) {
        tessera::testing::out() << "wayland_input_translation: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
