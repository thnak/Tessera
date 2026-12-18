// SPDX-License-Identifier: MIT
//
// Wayland seat touch and pointer shape (issue #1081): wl_touch contacts and the wp_cursor_shape_v1
// requests of the window backend, driven by the fake compositor
// (harness/fake_wayland_compositor.hpp) on a private socket, so no seat, panel or wall clock is
// involved beyond bounded socket polling.

#include "harness/fake_wayland_compositor.hpp"
#include "tessera/hal/cursor.hpp"
#include "tessera/hal/platform.hpp"
#include "tessera/hal/window.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/input.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

using fake_wayland::FakeCompositor;
using tessera::hal::CursorShape;
using tessera::hal::WindowEvent;
using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::PointerKind;

int failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "window_wayland_touch_cursor: " << message << "\n";
        ++failures;
    }
}

bool near(float a, float b) {
    return std::fabs(a - b) < 1e-4F;
}

// wp_cursor_shape_device_v1.shape wire values (cursor-shape-v1.xml).
constexpr std::uint32_t kShapePointer = 4;
constexpr std::uint32_t kShapeText = 9;
constexpr std::uint32_t kShapeGrab = 16;
constexpr std::uint32_t kTouchIdBase = 0x8000'0000U;

struct Fixture {
    // `keymap` is the xkb text the keyboard announces (empty: NO_KEYMAP); the repeat rate and delay
    // are what wl_keyboard.repeat_info reports.
    explicit Fixture(const char* label, std::uint32_t caps = 7)
        : socket("tessera-input-" + std::to_string(getpid()) + "-" + label),
          compositor(std::vector<std::uint32_t>{0}, -1, socket.c_str()),
          queue(64) {
        if (!compositor.ok()) {
            expect(false, std::string(label) + ": fake compositor socket");
            return;
        }
        compositor.seat().set_capabilities(caps);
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

    bool ready() {
        return pump_until(
            [&] { return compositor.seat().pointer_ready() && compositor.seat().touch_ready(); });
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

void check_touch() {
    Fixture f("touch");
    if (f.window == nullptr || !f.ready()) {
        expect(false, "touch: window or devices not ready");
        return;
    }
    auto& seat = f.compositor.seat();
    seat.touch_down(1, 10.0, 20.0);
    seat.touch_motion(1, 15.0, 26.0);
    seat.touch_down(2, 50.0, 60.0);
    seat.touch_up(1);
    seat.touch_up(2);
    const auto events = f.collect(5);
    if (events.size() != 5) {
        expect(false, "touch: expected 5 events, got " + std::to_string(events.size()));
        return;
    }
    expect(events[0].type == InputEventType::PointerDown &&
               events[0].pointer_kind == PointerKind::Touch && events[0].is_primary &&
               events[0].pointer_id >= kTouchIdBase && near(events[0].x, 10.0F) &&
               near(events[0].y, 20.0F),
           "first contact is a primary touch PointerDown");
    expect(events[1].type == InputEventType::PointerMove &&
               events[1].pointer_id == events[0].pointer_id && near(events[1].dx, 5.0F) &&
               near(events[1].dy, 6.0F),
           "motion keeps the contact id and carries its own delta");
    expect(events[2].type == InputEventType::PointerDown && !events[2].is_primary &&
               events[2].pointer_id != events[0].pointer_id,
           "a second contact is not primary and has its own id");
    expect(events[3].type == InputEventType::PointerUp &&
               events[3].pointer_id == events[0].pointer_id && near(events[3].x, 15.0F) &&
               near(events[3].y, 26.0F),
           "wl_touch.up ends the contact at its last position");
    expect(events[4].type == InputEventType::PointerUp &&
               events[4].pointer_id == events[2].pointer_id,
           "the second contact ends with its own id");
}

void check_touch_cancel() {
    Fixture f("touchcancel");
    if (f.window == nullptr || !f.ready()) {
        expect(false, "touchcancel: window or devices not ready");
        return;
    }
    auto& seat = f.compositor.seat();
    seat.touch_down(7, 3.0, 4.0);
    seat.touch_down(8, 5.0, 6.0);
    seat.touch_cancel();
    const auto events = f.collect(4);
    expect(events.size() == 4 && events[2].type == InputEventType::PointerCancel &&
               events[3].type == InputEventType::PointerCancel,
           "wl_touch.cancel cancels every live contact");
    seat.touch_up(7); // a stale up after the cancel is ignored
    seat.touch_down(9, 1.0, 1.0);
    const auto after = f.collect(1);
    expect(after.size() == 1 && after[0].type == InputEventType::PointerDown,
           "contacts after a cancel start cleanly");
}

void check_touch_capability_removed() {
    Fixture f("touchcap");
    if (f.window == nullptr || !f.ready()) {
        expect(false, "touchcap: window or devices not ready");
        return;
    }
    f.compositor.seat().touch_down(1, 2.0, 2.0);
    const auto first = f.collect(1);
    expect(first.size() == 1, "touchcap: down arrives");
    f.compositor.seat().set_capabilities(3);
    const auto events = f.collect(1);
    expect(events.size() == 1 && events[0].type == InputEventType::PointerCancel,
           "losing the touch capability cancels live contacts");
    expect(f.pump_until([&] { return !f.compositor.seat().touch_ready(); }),
           "the wl_touch is released");
}

#ifdef TESSERA_HAS_WAYLAND_CURSOR_SHAPE
void check_cursor_shape() {
    Fixture f("cursor");
    if (f.window == nullptr || !f.ready()) {
        expect(false, "cursor: window or devices not ready");
        return;
    }
    auto& seat = f.compositor.seat();
    // Unconsumed input makes the window's wait return at once, so drain it while polling.
    const auto wait = [&](auto done) {
        return f.pump_until([&] {
            InputEvent event;
            while (f.queue.pop(event)) {
            }
            return done();
        });
    };
    expect(f.window->supports_cursor(), "cursor: the compositor offers cursor-shape");
    // Before the pointer enters there is no serial to name: the request waits.
    f.window->set_cursor(CursorShape::Grab);
    expect(f.window->metrics().cursor == CursorShape::Grab, "cursor: metrics report the request");
    seat.pointer_enter(5.0, 5.0);
    expect(wait([&] { return seat.shape_calls() >= 1; }),
           "cursor: the pending shape is sent on enter");
    expect(seat.last_shape() == kShapeGrab && seat.last_shape_serial() == seat.enter_serial(),
           "cursor: set_shape carries the enter serial");
    f.window->set_cursor(CursorShape::Pointer);
    expect(wait([&] { return seat.shape_calls() >= 2; }), "cursor: a change is sent");
    expect(seat.last_shape() == kShapePointer, "cursor: Pointer maps to the pointer shape");
    // The compositor forgets the shape on leave; the next enter re-sends it with its new serial.
    f.window->set_cursor(CursorShape::Text);
    expect(wait([&] { return seat.shape_calls() >= 3; }), "cursor: Text is sent");
    const std::uint32_t first_serial = seat.enter_serial();
    seat.pointer_leave();
    seat.pointer_enter(6.0, 6.0);
    expect(wait([&] { return seat.shape_calls() >= 4; }),
           "cursor: re-sent after re-enter (calls " + std::to_string(seat.shape_calls()) +
               ", serial " + std::to_string(seat.enter_serial()) + " vs " +
               std::to_string(first_serial) + ")");
    expect(seat.last_shape() == kShapeText && seat.enter_serial() != first_serial &&
               seat.last_shape_serial() == seat.enter_serial(),
           "cursor: the re-sent shape uses the new serial");
    f.window->set_cursor(CursorShape::Hidden);
    expect(wait([&] { return seat.hide_calls() >= 1; }),
           "cursor: Hidden is a null-surface wl_pointer.set_cursor");
    expect(seat.shape_calls() == 4, "cursor: Hidden sends no shape");
}
#endif

} // namespace

int main() {
    check_touch();
    check_touch_cancel();
    check_touch_capability_removed();
#ifdef TESSERA_HAS_WAYLAND_CURSOR_SHAPE
    check_cursor_shape();
#endif
    if (failures != 0) {
        tessera::testing::err() << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "window_wayland_touch_cursor: all checks passed\n";
    return 0;
}
