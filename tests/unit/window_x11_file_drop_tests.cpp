// SPDX-License-Identifier: MIT
//
// Files dragged onto an X11 window (drag-and-drop-v1.md section 9). A second X connection plays the
// drag source and speaks XDND to a real Tessera window on Xvfb, including serving the selection, so
// the whole exchange runs without a pointer. Skips without DISPLAY. No wall-clock assertion.

#include "tessera/hal/platform.hpp"
#include "tessera/hal/window.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/input.hpp"
#include "window_x11_support.hpp"

#include <X11/Xatom.h>
#include <X11/Xlib.h>
// X.h defines `CursorShape` as an object-like macro, which would rewrite the HAL enumerator names,
// and `None`/`Bool`; only the first one reaches a header used here.
#ifdef CursorShape
#undef CursorShape
#endif

#include <cstdlib>
#include <string>
#include <vector>

namespace {

namespace ui = tessera::ui;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "window_x11_file_drop: " << message << "\n";
        ++failures;
    }
    return condition;
}

struct Source {
    explicit Source(const tessera::hal::Window& target_window)
        : app(target_window),
          display(XOpenDisplay(nullptr)),
          target(tessera::test::native_window(target_window)) {
        root = DefaultRootWindow(display);
        window = XCreateSimpleWindow(display, root, 0, 0, 10, 10, 0, 0, 0);
        XSetSelectionOwner(display, atom("XdndSelection"), window, CurrentTime);
        XSync(display, False);
    }
    ~Source() {
        XCloseDisplay(display);
    }
    Source(const Source&) = delete;
    Source& operator=(const Source&) = delete;

    Atom atom(const char* name) const {
        return XInternAtom(display, name, False);
    }

    long aware_version() const {
        tessera::test::sync_from_window(app, display);
        Atom type = 0;
        int format = 0;
        unsigned long count = 0;
        unsigned long remaining = 0;
        unsigned char* data = nullptr;
        long version = 0;
        if (XGetWindowProperty(display, target, atom("XdndAware"), 0, 1, False, XA_ATOM, &type,
                               &format, &count, &remaining, &data) == Success &&
            data != nullptr && count == 1) {
            version = *reinterpret_cast<long*>(data);
        }
        if (data != nullptr) {
            XFree(data);
        }
        return version;
    }

    void send(const char* type, long l1, long l2, long l3, long l4) const {
        XEvent event{};
        event.xclient.type = ClientMessage;
        event.xclient.window = target;
        event.xclient.message_type = atom(type);
        event.xclient.format = 32;
        event.xclient.data.l[0] = static_cast<long>(window);
        event.xclient.data.l[1] = l1;
        event.xclient.data.l[2] = l2;
        event.xclient.data.l[3] = l3;
        event.xclient.data.l[4] = l4;
        XSendEvent(display, target, False, NoEventMask, &event);
        XSync(display, False);
    }
    void enter(const char* type) const {
        send("XdndEnter", 5L << 24, static_cast<long>(atom(type)), 0, 0);
    }
    // At (x, y) inside the target window.
    void position(int x, int y) const {
        int root_x = 0;
        int root_y = 0;
        ::Window child = 0;
        XTranslateCoordinates(display, target, root, x, y, &root_x, &root_y, &child);
        const long packed = (static_cast<long>(root_x & 0xFFFF) << 16) | (root_y & 0xFFFF);
        send("XdndPosition", 0, packed, CurrentTime, static_cast<long>(atom("XdndActionCopy")));
    }

    // The next event of `type` the window sent to the source. `out` means something only on true.
    bool next(int type, XEvent& out) const {
        tessera::test::sync_from_window(app, display);
        while (XPending(display) > 0) {
            XNextEvent(display, &out);
            if (out.type == type) {
                return true;
            }
        }
        return false;
    }

    void answer_selection(const XSelectionRequestEvent& request, const std::string& data,
                          const char* type) const {
        XChangeProperty(display, request.requestor, request.property, atom(type), 8,
                        PropModeReplace, reinterpret_cast<const unsigned char*>(data.data()),
                        static_cast<int>(data.size()));
        XEvent reply{};
        reply.xselection.type = SelectionNotify;
        reply.xselection.requestor = request.requestor;
        reply.xselection.selection = request.selection;
        reply.xselection.target = request.target;
        reply.xselection.property = request.property;
        reply.xselection.time = request.time;
        XSendEvent(display, request.requestor, False, NoEventMask, &reply);
        XSync(display, False);
    }

    const tessera::hal::Window& app;
    Display* display = nullptr;
    ::Window target = 0;
    ::Window root = 0;
    ::Window window = 0;
};

struct Fixture {
    tessera::hal::Platform& platform;
    const tessera::hal::Window& window;
    ui::InputQueue& queue;

    // Hands the window everything the source (and the server, on its behalf) has sent.
    void pump() const {
        XSync(tessera::test::window_display(window), False);
        (void)platform.pump(0.0);
    }
    // The queued file drag events, oldest first; other input (focus) is skipped.
    std::vector<ui::InputEvent> drain() const {
        pump();
        std::vector<ui::InputEvent> events;
        ui::InputEvent event;
        while (queue.pop(event)) {
            if (event.type == ui::InputEventType::FileDragMove ||
                event.type == ui::InputEventType::FileDragLeave ||
                event.type == ui::InputEventType::FileDrop) {
                events.push_back(event);
            }
        }
        return events;
    }
};

bool is(const std::vector<ui::InputEvent>& events, ui::InputEventType type) {
    return events.size() == 1 && events[0].type == type;
}

void test_drop(const Fixture& fixture, Source& source) {
    XEvent event{};
    source.enter("text/uri-list");
    source.position(30, 20);
    const auto moved = fixture.drain();
    expect(is(moved, ui::InputEventType::FileDragMove) && moved[0].x == 30.0F &&
               moved[0].y == 20.0F,
           "a position arrives as a file drag move in window coordinates");
    expect(source.next(ClientMessage, event) &&
               event.xclient.message_type == source.atom("XdndStatus") &&
               (event.xclient.data.l[1] & 1) != 0,
           "the position is accepted");

    source.send("XdndDrop", 0, CurrentTime, 0, 0);
    fixture.pump();
    if (!expect(source.next(SelectionRequest, event), "the drop asks for the selection")) {
        return; // `event` holds another event: answering it would write to a made-up window
    }
    source.answer_selection(event.xselectionrequest,
                            "file:///tmp/a%20b.txt\r\nfile:///tmp/c\r\nhttp://x/y\r\n",
                            "text/uri-list");
    const auto dropped = fixture.drain();
    expect(is(dropped, ui::InputEventType::FileDrop), "the files arrive as one drop");
    if (dropped.size() == 1) {
        const ui::FileList files = fixture.queue.take_files(dropped[0].device_id);
        expect(files.paths == std::vector<std::string>{"/tmp/a b.txt", "/tmp/c"} &&
                   files.rejected == 1,
               "the URI list is decoded and the web link rejected");
        expect(dropped[0].x == 30.0F && dropped[0].y == 20.0F, "at the last position");
    }
    expect(source.next(ClientMessage, event) &&
               event.xclient.message_type == source.atom("XdndFinished") &&
               (event.xclient.data.l[1] & 1) != 0,
           "the source is told the drop was taken");
}

void test_leave_and_types(const Fixture& fixture, Source& source) {
    XEvent event{};
    // More than three types are listed on the source window.
    const Atom types[] = {source.atom("text/plain"), source.atom("a/b"), source.atom("c/d"),
                          source.atom("text/uri-list")};
    XChangeProperty(source.display, source.window, source.atom("XdndTypeList"), XA_ATOM, 32,
                    PropModeReplace, reinterpret_cast<const unsigned char*>(types), 4);
    source.send("XdndEnter", (5L << 24) | 1, 0, 0, 0);
    source.position(5, 5);
    expect(is(fixture.drain(), ui::InputEventType::FileDragMove), "the type list is read");
    source.send("XdndLeave", 0, 0, 0, 0);
    expect(is(fixture.drain(), ui::InputEventType::FileDragLeave), "leave arrives");

    source.enter("text/plain");
    source.position(5, 5);
    expect(fixture.drain().empty(), "a drag without files is not reported");
    bool refused = false;
    while (source.next(ClientMessage, event)) {
        refused = event.xclient.message_type == source.atom("XdndStatus") &&
                  (event.xclient.data.l[1] & 1) == 0;
    }
    expect(refused, "and is refused");
    source.send("XdndDrop", 0, CurrentTime, 0, 0);
    expect(fixture.drain().empty(), "nor dropped");
}

void test_bad_source(const Fixture& fixture, Source& source) {
    XEvent event{};
    source.enter("text/uri-list");
    source.position(1, 1);
    (void)fixture.drain();
    source.send("XdndDrop", 0, CurrentTime, 0, 0);
    fixture.pump();
    if (!expect(source.next(SelectionRequest, event), "the selection is requested")) {
        return;
    }
    source.answer_selection(event.xselectionrequest, std::string(ui::kMaxUriListBytes + 100, 'a'),
                            "text/uri-list");
    const auto dropped = fixture.drain();
    expect(is(dropped, ui::InputEventType::FileDrop) &&
               fixture.queue.take_files(dropped[0].device_id).paths.empty(),
           "an over-long list delivers no path");

    // A source that dies mid-drag: the replies to it fail without killing the process.
    {
        Source dying(source.app);
        dying.enter("text/uri-list");
        dying.position(2, 2);
        expect(is(fixture.drain(), ui::InputEventType::FileDragMove), "the dying source arrives");
        XDestroyWindow(dying.display, dying.window);
        XSync(dying.display, False);
        dying.send("XdndDrop", 0, CurrentTime, 0, 0);
        fixture.pump(); // the drop converts a selection whose owner is gone
        expect(is(fixture.drain(), ui::InputEventType::FileDragLeave),
               "a dead source ends the drag as a leave");
    }
}

// A source window that never existed, as any client may claim in a message: every request made
// against it is refused by the server, and none of them may reach the default error handler.
void test_invalid_source(const Fixture& fixture, Source& source) {
    const ::Window real = source.window;
    source.window = 0x1FFFFFFF;
    source.send("XdndEnter", (5L << 24) | 1, 0, 0, 0); // asks for the type list of that window
    source.position(4, 4);                             // answers it with a status
    expect(fixture.drain().empty(), "a source whose types cannot be read offers no files");
    source.send("XdndDrop", 0, CurrentTime, 0, 0); // answers it with a refusal
    expect(fixture.drain().empty(), "and drops nothing");
    source.enter("text/uri-list");
    source.position(4, 4);
    expect(is(fixture.drain(), ui::InputEventType::FileDragMove), "inline types are taken");
    source.send("XdndDrop", 0, CurrentTime, 0, 0);
    fixture.pump();
    expect(is(fixture.drain(), ui::InputEventType::FileDragLeave), "the drop ends as a leave");
    source.window = real;
}

} // namespace

int main() {
    const char* display_name = std::getenv("DISPLAY");
    if (display_name == nullptr || display_name[0] == '\0') {
        tessera::testing::out() << "window_x11_file_drop: skipped (DISPLAY is not set)\n";
        return 0;
    }
    setenv("TESSERA_WINDOW_BACKEND", "x11", 1);
    auto platform = tessera::hal::create_platform(tessera::hal::PlatformDesc{});
    if (platform == nullptr) {
        tessera::testing::err() << "window_x11_file_drop: no platform\n";
        return 1;
    }
    tessera::hal::WindowDesc desc;
    desc.title = "Tessera X11 file drop test";
    desc.width = 320;
    desc.height = 200;
    auto window = platform->create_window(desc);
    if (window == nullptr) {
        tessera::testing::err() << "window_x11_file_drop: no window\n";
        return 1;
    }
    ui::InputQueue queue;
    window->set_input_queue(&queue);
    const Fixture fixture{*platform, *window, queue};
    (void)fixture.drain();

    Source source(*window);
    expect(window->supports_file_drop(), "X11 supports file drop");
    expect(source.aware_version() == 0, "a window is not a target until asked");
    source.enter("text/uri-list");
    source.position(3, 3);
    expect(fixture.drain().empty(), "and ignores a drag");

    window->set_file_drop_enabled(true);
    expect(source.aware_version() == 5, "enabling advertises XDND 5");
    test_drop(fixture, source);
    test_leave_and_types(fixture, source);
    test_bad_source(fixture, source);
    test_invalid_source(fixture, source);

    window->set_file_drop_enabled(false);
    expect(source.aware_version() == 0, "disabling removes the property");
    window->set_input_queue(nullptr);
    return failures == 0 ? 0 : 1;
}
