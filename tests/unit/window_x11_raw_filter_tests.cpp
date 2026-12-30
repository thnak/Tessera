// SPDX-License-Identifier: MIT
//
// The raw per-window OS event filter on X11 (issue #1849): a callback sees the `XEvent` before
// Tessera handles it and may consume it. The coexistence assertion is the point of this test - a
// consumed ClientMessage never becomes a `Close`, while the same message unconsumed still does, and
// a non-consumed ConfigureNotify still becomes a `Resize`. Deterministic: the server is Xvfb, no
// wall-clock assertion is made.

#include "tessera/hal/platform.hpp"
#include "tessera/hal/window.hpp"
#include "tessera/testing/err_stream.hpp"
#include "window_x11_support.hpp"

#include <X11/Xlib.h>
// X.h defines `CursorShape` as an object-like macro, which would rewrite the HAL enumerator names;
// drop it exactly as window_cursor_x11.hpp does.
#ifdef CursorShape
#undef CursorShape
#endif

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>

namespace {

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "window_x11_raw_filter: " << message << "\n";
    }
    return condition;
}

bool contains_event(const std::array<tessera::hal::WindowEvent, 32>& events, std::size_t count,
                    tessera::hal::WindowEventType type) {
    for (std::size_t index = 0; index < count; ++index) {
        if (events[index].type == type) {
            return true;
        }
    }
    return false;
}

// What the filter observed, for the assertions. The filter itself must stay allocation-free, so it
// records into this bounded struct through the `user` pointer.
struct FilterRecord {
    std::size_t calls = 0;
    std::size_t configure_notify = 0;
    std::size_t client_message = 0;
    bool every_event_opaque = true;
    bool consumed_client_message = false;

    void observe(const tessera::hal::RawOsEvent& raw) {
        ++calls;
        every_event_opaque = every_event_opaque && raw.system == tessera::hal::WindowSystem::Xlib &&
                             raw.event != nullptr;
        if (raw.type == ConfigureNotify) {
            ++configure_notify;
        }
        if (raw.type == ClientMessage) {
            ++client_message;
        }
    }
};

bool consume_client_messages(void* user, const tessera::hal::RawOsEvent& raw) {
    auto* record = static_cast<FilterRecord*>(user);
    record->observe(raw);
    if (raw.type == ClientMessage) {
        record->consumed_client_message = true;
        return true;
    }
    return false;
}

bool observe_only(void* user, const tessera::hal::RawOsEvent& raw) {
    static_cast<FilterRecord*>(user)->observe(raw);
    return false;
}

// Posts the WM_DELETE_WINDOW ClientMessage the window manager's close button sends, from a second
// connection. XFlush makes it visible to the server before the owning thread pumps.
bool send_delete(::Window target) {
    Display* display = XOpenDisplay(nullptr);
    if (display == nullptr) {
        return false;
    }
    const Atom protocols = XInternAtom(display, "WM_PROTOCOLS", False);
    const Atom delete_window = XInternAtom(display, "WM_DELETE_WINDOW", False);
    XClientMessageEvent message{};
    message.type = ClientMessage;
    message.display = display;
    message.window = target;
    message.message_type = protocols;
    message.format = 32;
    message.data.l[0] = static_cast<long>(delete_window);
    message.data.l[1] = CurrentTime;
    XEvent event{};
    event.xclient = message;
    const bool sent = XSendEvent(display, target, False, NoEventMask, &event) != 0;
    XFlush(display);
    XCloseDisplay(display);
    return sent;
}

} // namespace

int main() {
    using tessera::hal::WindowEvent;
    using tessera::hal::WindowEventType;

    const char* display_name = std::getenv("DISPLAY");
    if (display_name == nullptr || display_name[0] == '\0') {
        tessera::testing::out() << "window_x11_raw_filter: skipped (DISPLAY is not set)\n";
        return 0;
    }
    setenv("TESSERA_WINDOW_BACKEND", "x11", 1);
    Display* display = XOpenDisplay(nullptr);
    if (display == nullptr) {
        tessera::testing::out() << "window_x11_raw_filter: skipped (cannot open DISPLAY)\n";
        return 0;
    }

    auto platform = tessera::hal::create_platform(tessera::hal::PlatformDesc{});
    if (!expect(platform != nullptr, "create_platform returns an X11 platform")) {
        XCloseDisplay(display);
        return 1;
    }

    tessera::hal::WindowDesc desc;
    desc.title = "Tessera X11 raw filter test " + std::to_string(CurrentTime);
    desc.width = 320;
    desc.height = 200;
    desc.visible = false;

    auto window = platform->create_window(desc);
    if (!expect(window != nullptr, "create_window returns a window")) {
        XCloseDisplay(display);
        return 1;
    }
    if (!expect(window->supports_raw_event_filter(), "the X11 backend supports the raw filter")) {
        XCloseDisplay(display);
        return 1;
    }
    const auto native_handle = window->native_handle();
    const auto native =
        static_cast<::Window>(reinterpret_cast<std::uintptr_t>(native_handle.window));
    if (!expect(native != 0, "the window exposes a native X11 id")) {
        XCloseDisplay(display);
        return 1;
    }

    std::array<WindowEvent, 32> events{};
    // Settle the creation-time configure/expose traffic before the assertions.
    tessera::test::deliver(display, *window, *platform);
    (void)window->poll_events(events);

    // An unconsumed event still reaches Tessera: a resize the filter observes but lets through
    // becomes exactly the normalized Resize it would without a filter.
    FilterRecord record;
    window->set_raw_event_filter(&observe_only, &record);
    XResizeWindow(display, native, 480, 320);
    tessera::test::deliver(display, *window, *platform);
    const std::size_t resize_count = window->poll_events(events);
    if (!expect(record.configure_notify > 0, "the raw filter saw the ConfigureNotify") ||
        !expect(record.every_event_opaque, "every raw event carries the XEvent") ||
        !expect(contains_event(events, resize_count, WindowEventType::Resize),
                "an unconsumed ConfigureNotify still becomes a Resize")) {
        XCloseDisplay(display);
        return 2;
    }

    // A consumed message never reaches Tessera: the same WM_DELETE_WINDOW ClientMessage that is a
    // `Close` below produces no event while the filter consumes it.
    FilterRecord consuming;
    window->set_raw_event_filter(&consume_client_messages, &consuming);
    if (!expect(send_delete(native), "the close ClientMessage is sent")) {
        XCloseDisplay(display);
        return 3;
    }
    tessera::test::deliver(display, *window, *platform);
    if (!expect(consuming.client_message > 0 && consuming.consumed_client_message,
                "the raw filter saw and consumed the ClientMessage") ||
        !expect(window->poll_events(events) == 0,
                "a consumed ClientMessage never reaches Tessera")) {
        XCloseDisplay(display);
        return 4;
    }

    // Clearing the filter restores the normal path: the same message is now a Close.
    window->set_raw_event_filter(nullptr);
    if (!expect(send_delete(native), "the second close ClientMessage is sent")) {
        XCloseDisplay(display);
        return 5;
    }
    tessera::test::deliver(display, *window, *platform);
    const std::size_t close_count = window->poll_events(events);
    if (!expect(contains_event(events, close_count, WindowEventType::Close),
                "an unconsumed ClientMessage becomes a Close")) {
        XCloseDisplay(display);
        return 6;
    }

    window.reset();
    XCloseDisplay(display);
    tessera::testing::out() << "window_x11_raw_filter: ok\n";
    return 0;
}
