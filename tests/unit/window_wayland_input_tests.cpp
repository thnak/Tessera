// SPDX-License-Identifier: MIT
//
// Wayland seat input (issue #155 follow-up): wl_pointer and wl_keyboard events from a fake
// compositor reach the application's ui::InputQueue as normalized events, the wait wakes for input,
// and a removed capability stops delivery.
//
// Headless and deterministic: the fake compositor (harness/fake_wayland_compositor.hpp) runs
// in-process on a private socket and sends exactly the events a test commands, so no seat, panel
// or wall clock is involved beyond bounded polling of the socket.

#include "harness/fake_wayland_compositor.hpp"
#include "tessera/testing/err_stream.hpp"
#ifdef TESSERA_TEST_XKB
#include "harness/xkb_test_keymap.hpp"
#endif
#include "tessera/hal/platform.hpp"
#include "tessera/hal/window.hpp"
#include "tessera/ui/input.hpp"
#include "tessera/ui/key_code.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

using fake_wayland::FakeCompositor;
using tessera::hal::WindowEvent;
using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::Modifier;

int failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "window_wayland_input: " << message << "\n";
        ++failures;
    }
}

bool near(float a, float b) {
    return std::fabs(a - b) < 1e-4F;
}

constexpr std::uint32_t kBtnLeft = 0x110;
constexpr std::uint32_t kKeyA = 30;
constexpr std::uint32_t kKeyLeftCtrl = 29;
constexpr std::uint32_t kShiftMask = 1;
constexpr std::uint32_t kLockMask = 2;

struct Fixture {
    // `keymap` is the xkb text the keyboard announces (empty: NO_KEYMAP); the repeat rate and delay
    // are what wl_keyboard.repeat_info reports.
    explicit Fixture(const char* label, std::uint32_t caps = 3, const std::string& keymap = {},
                     std::int32_t repeat_rate = 25, std::int32_t repeat_delay_ms = 600)
        : socket("tessera-input-" + std::to_string(getpid()) + "-" + label),
          compositor(std::vector<std::uint32_t>{0}, -1, socket.c_str()),
          queue(64) {
        if (!compositor.ok()) {
            expect(false, std::string(label) + ": fake compositor socket");
            return;
        }
        compositor.seat().set_capabilities(caps);
        if (!keymap.empty()) {
            compositor.seat().set_keymap(keymap);
        }
        compositor.seat().set_repeat_info(repeat_rate, repeat_delay_ms);
        setenv("WAYLAND_DISPLAY", socket.c_str(), 1);
        platform = tessera::hal::create_platform(tessera::hal::PlatformDesc{});
        tessera::hal::WindowDesc desc;
        desc.title = std::string("Tessera Wayland input ") + label;
        desc.width = 320;
        desc.height = 200;
        desc.visible = false;
        window = platform != nullptr ? platform->create_window(desc) : nullptr;
        if (window == nullptr) {
            expect(false, std::string(label) + ": create_window");
            return;
        }
        window->set_input_queue(&queue);
    }

    // Pumps the window until `done` holds, bounded.
    template<typename Done> bool pump_until(Done done, int attempts = 300) {
        std::array<WindowEvent, 16> events{};
        for (int attempt = 0; attempt < attempts; ++attempt) {
            (void)platform->pump(0.01);
            (void)window->poll_events(events);
            if (done()) {
                return true;
            }
        }
        return false;
    }

    bool ready(bool pointer, bool keyboard) {
        return pump_until([&] {
            return (!pointer || compositor.seat().pointer_ready()) &&
                   (!keyboard || compositor.seat().keyboard_ready());
        });
    }

    // Waits for `count` queued events and pops them all.
    std::vector<InputEvent> collect(std::size_t count) {
        std::size_t seen = 0;
        std::vector<InputEvent> out;
        (void)pump_until([&] {
            InputEvent event;
            while (queue.pop(event)) {
                out.push_back(event);
                ++seen;
            }
            return seen >= count;
        });
        return out;
    }

    std::string socket;
    FakeCompositor compositor;
    std::unique_ptr<tessera::hal::Platform> platform;
    tessera::ui::InputQueue queue;
    std::unique_ptr<tessera::hal::Window> window;
};

void check_pointer() {
    Fixture f("pointer");
    if (f.window == nullptr || !f.ready(true, true)) {
        expect(false, "pointer: window or devices not ready");
        return;
    }
    f.compositor.seat().pointer_enter(10.0, 20.0);
    f.compositor.seat().pointer_motion(30.0, 40.0);
    f.compositor.seat().pointer_button(kBtnLeft, true);
    f.compositor.seat().pointer_button(kBtnLeft, false);
    f.compositor.seat().pointer_axis(0, 20.0);
    f.compositor.seat().pointer_axis(1, -5.0);
    const auto events = f.collect(6);
    if (events.size() != 6) {
        expect(false, "pointer: expected 6 events, got " + std::to_string(events.size()));
        return;
    }
    expect(events[0].type == InputEventType::PointerMove && near(events[0].x, 10.0F) &&
               near(events[0].y, 20.0F),
           "enter is a PointerMove at the enter point");
    expect(events[1].type == InputEventType::PointerMove && near(events[1].dx, 20.0F) &&
               near(events[1].dy, 20.0F),
           "motion carries the delta from the last position");
    expect(events[2].type == InputEventType::PointerDown &&
               events[2].button == tessera::ui::PointerButton::Left && near(events[2].x, 30.0F) &&
               near(events[2].pressure, 0.5F),
           "BTN_LEFT press is a PointerDown at the last position");
    expect(events[3].type == InputEventType::PointerUp &&
               events[3].button == tessera::ui::PointerButton::Left &&
               near(events[3].pressure, 0.0F),
           "BTN_LEFT release is a PointerUp");
    expect(events[4].type == InputEventType::Wheel && near(events[4].dy, 2.0F) &&
               near(events[4].dx, 0.0F),
           "vertical axis 20 is two notches down");
    expect(events[5].type == InputEventType::Wheel && near(events[5].dx, -0.5F),
           "horizontal axis -5 is half a notch left");
}

void check_cancel_on_leave() {
    Fixture f("cancel");
    if (f.window == nullptr || !f.ready(true, true)) {
        expect(false, "cancel: window or devices not ready");
        return;
    }
    f.compositor.seat().pointer_enter(5.0, 6.0);
    f.compositor.seat().pointer_button(kBtnLeft, true);
    f.compositor.seat().pointer_leave();
    const auto events = f.collect(3);
    expect(events.size() == 3 && events[2].type == InputEventType::PointerCancel,
           "leaving with a button down cancels the pointer");
}

void check_keyboard() {
    Fixture f("keyboard");
    if (f.window == nullptr || !f.ready(true, true)) {
        expect(false, "keyboard: window or devices not ready");
        return;
    }
    f.compositor.seat().keyboard_enter();
    f.compositor.seat().modifiers(kShiftMask, kLockMask);
    f.compositor.seat().key(kKeyA, true);
    f.compositor.seat().key(kKeyA, false);
    f.compositor.seat().key(kKeyLeftCtrl, true);
    f.compositor.seat().keyboard_leave();
    const auto events = f.collect(5);
    if (events.size() != 5) {
        expect(false, "keyboard: expected 5 events, got " + std::to_string(events.size()));
        return;
    }
    expect(events[0].type == InputEventType::Focus, "keyboard enter is Focus");
    expect(events[1].type == InputEventType::KeyDown && events[1].key == 'A' &&
               (static_cast<int>(events[1].modifiers) & static_cast<int>(Modifier::Shift)) != 0 &&
               (static_cast<int>(events[1].modifiers) & static_cast<int>(Modifier::CapsLock)) != 0,
           "KEY_A is a KeyDown 'A' carrying the Shift and CapsLock mask");
    expect(events[2].type == InputEventType::KeyUp && events[2].key == 'A', "KEY_A release");
    expect(events[3].type == InputEventType::KeyDown && events[3].key == tessera::ui::key::kControl,
           "KEY_LEFTCTRL is the Control key");
    expect(events[4].type == InputEventType::Blur, "keyboard leave is Blur");
}

void check_wait_wakes_for_input() {
    Fixture f("wake");
    if (f.window == nullptr || !f.ready(true, false)) {
        expect(false, "wake: window or devices not ready");
        return;
    }
    f.compositor.seat().pointer_enter(1.0, 1.0);
    bool woke = false;
    for (int attempt = 0; attempt < 100 && !woke; ++attempt) {
        (void)f.platform->pump(0.05);
        woke = !f.queue.empty();
    }
    expect(woke, "the platform pump returns once input is queued");
    expect(!f.queue.empty(), "the queued input is still there for the application");
}

void check_capability_removed() {
    Fixture f("caps");
    if (f.window == nullptr || !f.ready(true, true)) {
        expect(false, "caps: window or devices not ready");
        return;
    }
    f.compositor.seat().set_capabilities(2); // keyboard only
    const bool gone = f.pump_until([&] { return !f.compositor.seat().pointer_ready(); });
    expect(gone, "dropping the pointer capability releases the wl_pointer");
    expect(f.compositor.seat().keyboard_ready(), "the keyboard stays bound");
}

void check_no_queue_is_safe() {
    Fixture f("noqueue");
    if (f.window == nullptr || !f.ready(true, true)) {
        expect(false, "noqueue: window or devices not ready");
        return;
    }
    f.window->set_input_queue(nullptr);
    f.compositor.seat().pointer_enter(1.0, 1.0);
    f.compositor.seat().key(kKeyA, true);
    (void)f.pump_until([] { return false; }, 20);
    expect(f.queue.empty(), "with no queue installed input is dropped, not buffered");
}

#ifdef TESSERA_TEST_XKB

constexpr std::uint32_t kKeyY = 21;
constexpr std::uint32_t kKeyLeftShift = 42;
constexpr std::uint32_t kControlMask = 4;

// With the queue empty each wait really blocks, so this spans several repeat intervals of the
// 200 Hz tests; anything queued meanwhile is a repeat that should not have fired.
void quiet_for_a_while(Fixture& f, const char* message) {
    (void)f.pump_until([&] { return false; }, 25);
    expect(f.queue.empty(), message);
}

std::vector<std::uint32_t> text_of(const std::vector<InputEvent>& events) {
    std::vector<std::uint32_t> text;
    for (const InputEvent& event : events) {
        if (event.type == InputEventType::Text) {
            text.push_back(event.text_codepoint);
        }
    }
    return text;
}

void check_layout_and_text() {
    // Repeat disabled (rate 0) so no repeat events interleave with the exact sequence.
    Fixture f("text", 3, xkb_test::keymap_text("de", "nodeadkeys"), 0, 0);
    if (f.window == nullptr || !f.ready(false, true)) {
        expect(false, "text: window or devices not ready");
        return;
    }
    f.compositor.seat().keyboard_enter();
    f.compositor.seat().key(kKeyY, true);
    f.compositor.seat().key(kKeyY, false);
    f.compositor.seat().modifiers(kShiftMask, 0);
    f.compositor.seat().key(kKeyY, true);
    f.compositor.seat().key(kKeyY, false);
    f.compositor.seat().modifiers(kControlMask, 0);
    f.compositor.seat().key(kKeyY, true);
    f.compositor.seat().key(kKeyY, false);
    const auto events = f.collect(1 + 3 + 3 + 2);
    if (events.size() != 9) {
        expect(false, "text: expected 9 events, got " + std::to_string(events.size()));
        return;
    }
    expect(events[1].type == InputEventType::KeyDown && events[1].key == 'Z',
           "the Y position on a German layout is the logical key Z, not the QWERTY Y");
    expect(events[2].type == InputEventType::Text && events[2].text_codepoint == 'z',
           "and it types z");
    expect(events[3].type == InputEventType::KeyUp && events[3].key == 'Z', "release is a KeyUp Z");
    expect(events[4].type == InputEventType::KeyDown && events[5].type == InputEventType::Text &&
               events[5].text_codepoint == 'Z' &&
               (static_cast<int>(events[5].modifiers) & static_cast<int>(Modifier::Shift)) != 0,
           "Shift+Y types Z and the Text event carries the modifiers from the keymap state");
    expect(text_of(events).size() == 2, "Ctrl+Y is a shortcut chord: a KeyDown and no Text");
}

void check_layout_switch_at_runtime() {
    Fixture f("switch", 3, xkb_test::keymap_text("us"), 0, 0);
    if (f.window == nullptr || !f.ready(false, true)) {
        expect(false, "switch: window or devices not ready");
        return;
    }
    f.compositor.seat().key(kKeyY, true);
    f.compositor.seat().key(kKeyY, false);
    auto events = f.collect(3);
    expect(events.size() == 3 && events[0].key == 'Y' && events[1].text_codepoint == 'y',
           "us layout: the Y position types y");
    f.compositor.seat().send_keymap(xkb_test::keymap_text("de", "nodeadkeys"));
    f.compositor.seat().key(kKeyY, true);
    f.compositor.seat().key(kKeyY, false);
    events = f.collect(3);
    expect(events.size() == 3 && events[0].key == 'Z' && events[1].text_codepoint == 'z',
           "after a keymap event the same scancode follows the new layout");
}

void check_dead_key_compose() {
    const std::string path = "window_wayland_compose_" + std::to_string(getpid()) + ".txt";
    {
        std::ofstream compose(path);
        compose << "<dead_acute> <a> : \"\xc3\xa1\" aacute\n";
    }
    setenv("XCOMPOSEFILE", path.c_str(), 1);
    Fixture f("compose", 3, xkb_test::keymap_text("de"), 0, 0);
    unsetenv("XCOMPOSEFILE");
    if (f.window == nullptr || !f.ready(false, true)) {
        expect(false, "compose: window or devices not ready");
        return;
    }
    f.compositor.seat().key(13, true); // dead acute
    f.compositor.seat().key(13, false);
    f.compositor.seat().key(kKeyA, true);
    f.compositor.seat().key(kKeyA, false);
    const auto events = f.collect(5); // dead down/up, a down, Text, a up
    const auto text = text_of(events);
    expect(events.size() == 5 && text.size() == 1 && text[0] == 0xE1,
           "a dead key then a types the composed U+00E1 once, and the dead key types nothing");
    std::remove(path.c_str());
}

void check_key_repeat() {
    // 200 per second after 40 ms: fast enough for a quick test, slow enough to count.
    Fixture f("repeat", 3, xkb_test::keymap_text("us"), 200, 40);
    if (f.window == nullptr || !f.ready(false, true)) {
        expect(false, "repeat: window or devices not ready");
        return;
    }
    f.compositor.seat().key(kKeyA, true);
    auto events = f.collect(2); // the press and its text
    expect(events.size() >= 2 && !events[0].repeat, "the physical press is not a repeat");
    // The wait itself must wake for the repeat deadline, with no other traffic on the socket.
    const auto start = std::chrono::steady_clock::now();
    (void)f.platform->pump(2.0);
    const double waited =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    expect(waited < 1.0, "the platform pump wakes for the next key repeat");
    events = f.collect(4);
    bool repeats_ok = events.size() >= 4;
    for (std::size_t i = 0; i + 1 < events.size(); i += 2) {
        repeats_ok = repeats_ok && events[i].type == InputEventType::KeyDown && events[i].repeat &&
                     events[i + 1].type == InputEventType::Text &&
                     events[i + 1].text_codepoint == 'a';
    }
    expect(repeats_ok, "a held key repeats KeyDown(repeat) plus its Text");
    f.compositor.seat().key(kKeyA, false);
    // Release stops the repeat: once the KeyUp is consumed, a quiet queue stays quiet.
    bool released = false;
    (void)f.pump_until([&] {
        InputEvent event;
        while (f.queue.pop(event)) {
            released = released || event.type == InputEventType::KeyUp;
        }
        return released;
    });
    expect(released, "the release reaches the application");
    quiet_for_a_while(f, "releasing the key stops the repeat");
}

void check_modifier_and_leave_do_not_repeat() {
    Fixture f("norepeat", 3, xkb_test::keymap_text("us"), 200, 20);
    if (f.window == nullptr || !f.ready(false, true)) {
        expect(false, "norepeat: window or devices not ready");
        return;
    }
    f.compositor.seat().key(kKeyLeftShift, true);
    expect(f.collect(1).size() == 1, "the modifier press arrives");
    quiet_for_a_while(f, "a modifier key does not repeat");
    f.compositor.seat().key(kKeyA, true);
    f.compositor.seat().keyboard_leave();
    (void)f.collect(3); // KeyDown, Text, Blur
    quiet_for_a_while(f, "losing keyboard focus stops the repeat");
}

#endif // TESSERA_TEST_XKB

} // namespace

int main() {
    check_pointer();
    check_cancel_on_leave();
    check_keyboard();
    check_wait_wakes_for_input();
    check_capability_removed();
    check_no_queue_is_safe();
#ifdef TESSERA_TEST_XKB
    check_layout_and_text();
    check_layout_switch_at_runtime();
    check_dead_key_compose();
    check_key_repeat();
    check_modifier_and_leave_do_not_repeat();
#endif
    if (failures == 0) {
        tessera::testing::out() << "window_wayland_input: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
