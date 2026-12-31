// SPDX-License-Identifier: MIT

#include "tessera/ui/key_code.hpp"
#include "window_wayland_input_translation.hpp"

namespace tessera::hal::wayland {
namespace {

// xkb real-modifier bits in the conventional order.
constexpr std::uint32_t kShift = 1U << 0;
constexpr std::uint32_t kLock = 1U << 1;
constexpr std::uint32_t kControl = 1U << 2;
constexpr std::uint32_t kMod1 = 1U << 3;
constexpr std::uint32_t kMod2 = 1U << 4;
constexpr std::uint32_t kMod4 = 1U << 6;

constexpr std::uint32_t kBtnLeft = 0x110;
constexpr std::uint32_t kBtnRight = 0x111;
constexpr std::uint32_t kBtnMiddle = 0x112;
constexpr std::uint32_t kBtnSide = 0x113;
constexpr std::uint32_t kBtnExtra = 0x114;
constexpr std::uint32_t kBtnForward = 0x115;
constexpr std::uint32_t kBtnBack = 0x116;

struct KeyEntry {
    std::uint32_t code;
    ui::KeyCode key;
};

// KEY_* scancodes from linux/input-event-codes.h.
constexpr KeyEntry kKeys[] = {
    {1, ui::key::kEscape},
    {14, ui::key::kBackspace},
    {15, ui::key::kTab},
    {28, ui::key::kEnter},
    {96, ui::key::kEnter},
    {57, ui::key::kSpace},
    {110, ui::key::kInsert},
    {111, ui::key::kDelete},
    {102, ui::key::kHome},
    {107, ui::key::kEnd},
    {104, ui::key::kPageUp},
    {109, ui::key::kPageDown},
    {105, ui::key::kArrowLeft},
    {103, ui::key::kArrowUp},
    {106, ui::key::kArrowRight},
    {108, ui::key::kArrowDown},
    {158, ui::key::kBrowserBack},    // KEY_BACK
    {159, ui::key::kBrowserForward}, // KEY_FORWARD
    {42, ui::key::kShift},
    {54, ui::key::kShift},
    {29, ui::key::kControl},
    {97, ui::key::kControl},
    {56, ui::key::kAlt},
    {100, ui::key::kAlt},
    {125, ui::key::kMeta},
    {126, ui::key::kMeta},
    {58, ui::key::kCapsLock},
    {87, ui::key::kF1 + 10},
    {88, ui::key::kF1 + 11},
    // Digits row: KEY_1..KEY_9, KEY_0.
    {2, '1'},
    {3, '2'},
    {4, '3'},
    {5, '4'},
    {6, '5'},
    {7, '6'},
    {8, '7'},
    {9, '8'},
    {10, '9'},
    {11, '0'},
    // Letters by QWERTY position.
    {16, 'Q'},
    {17, 'W'},
    {18, 'E'},
    {19, 'R'},
    {20, 'T'},
    {21, 'Y'},
    {22, 'U'},
    {23, 'I'},
    {24, 'O'},
    {25, 'P'},
    {30, 'A'},
    {31, 'S'},
    {32, 'D'},
    {33, 'F'},
    {34, 'G'},
    {35, 'H'},
    {36, 'J'},
    {37, 'K'},
    {38, 'L'},
    {44, 'Z'},
    {45, 'X'},
    {46, 'C'},
    {47, 'V'},
    {48, 'B'},
    {49, 'N'},
    {50, 'M'},
};

constexpr std::uint32_t kKeyF1 = 59;
constexpr std::uint32_t kKeyF10 = 68;

} // namespace

ui::PointerButton button_from_evdev(std::uint32_t code) {
    switch (code) {
    case kBtnLeft:
        return ui::PointerButton::Left;
    case kBtnRight:
        return ui::PointerButton::Right;
    case kBtnMiddle:
        return ui::PointerButton::Middle;
    case kBtnSide:
    case kBtnBack:
        return ui::PointerButton::Back;
    case kBtnExtra:
    case kBtnForward:
        return ui::PointerButton::Forward;
    default:
        return ui::PointerButton::Other;
    }
}

ui::KeyCode key_from_evdev(std::uint32_t code) {
    if (code >= kKeyF1 && code <= kKeyF10) {
        return ui::key::kF1 + (code - kKeyF1);
    }
    for (const KeyEntry& entry : kKeys) {
        if (entry.code == code) {
            return entry.key;
        }
    }
    return ui::key::kUnknown;
}

ui::Modifier modifiers_from_xkb_mask(std::uint32_t mask) {
    ui::Modifier modifiers = ui::Modifier::None;
    if ((mask & kShift) != 0) {
        modifiers = modifiers | ui::Modifier::Shift;
    }
    if ((mask & kLock) != 0) {
        modifiers = modifiers | ui::Modifier::CapsLock;
    }
    if ((mask & kControl) != 0) {
        modifiers = modifiers | ui::Modifier::Control;
    }
    if ((mask & kMod1) != 0) {
        modifiers = modifiers | ui::Modifier::Alt;
    }
    if ((mask & kMod2) != 0) {
        modifiers = modifiers | ui::Modifier::NumLock;
    }
    if ((mask & kMod4) != 0) {
        modifiers = modifiers | ui::Modifier::Meta;
    }
    return modifiers;
}

float notches_from_axis(double value) {
    return static_cast<float>(value / kAxisUnitsPerNotch);
}

} // namespace tessera::hal::wayland
