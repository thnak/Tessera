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
#include "tessera/hal/window.hpp"
#include "tessera/ui/input.hpp"
#include "tessera/ui/key_code.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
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
        std::cerr << "window_wayland_input: " << message << "\n";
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
    explicit Fixture(const char* label, std::uint32_t caps = 3)
        : socket("tessera-input-" + std::to_string(getpid()) + "-" + label),
          compositor(std::vector<std::uint32_t>{0}, -1, socket.c_str()),
          queue(64) {
        if (!compositor.ok()) {
            expect(false, std::string(label) + ": fake compositor socket");
            return;
        }
        compositor.seat().set_capabilities(caps);
        setenv("WAYLAND_DISPLAY", socket.c_str(), 1);
        tessera::hal::WindowDesc desc;
        desc.title = std::string("Tessera Wayland input ") + label;
        desc.width = 320;
        desc.height = 200;
        desc.visible = false;
        window = tessera::hal::create_window(desc);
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
            (void)window->wait_for_events(0.01);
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
        woke = f.window->wait_for_events(0.05);
    }
    expect(woke, "wait_for_events returns true once input is queued");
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

} // namespace

int main() {
    check_pointer();
    check_cancel_on_leave();
    check_keyboard();
    check_wait_wakes_for_input();
    check_capability_removed();
    check_no_queue_is_safe();
    if (failures == 0) {
        std::cout << "window_wayland_input: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
