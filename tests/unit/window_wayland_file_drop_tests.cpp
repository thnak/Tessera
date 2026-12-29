// SPDX-License-Identifier: MIT
//
// Files dragged onto a Wayland window (drag-and-drop-v1.md section 9): a fake compositor offers
// `text/uri-list` over the window's surface and reads back what the client asked of the offer, so
// the data device protocol, including the pipe transfer, runs without a desktop.

#include "harness/fake_wayland_compositor.hpp"
#include "tessera/hal/platform.hpp"
#include "tessera/hal/window.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/input.hpp"

#include <array>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

using fake_wayland::FakeCompositor;
using tessera::hal::WindowEvent;
using tessera::ui::InputEvent;
using tessera::ui::InputEventType;

int failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "window_wayland_file_drop: " << message << "\n";
        ++failures;
    }
}

struct Fixture {
    Fixture()
        : socket("tessera-drop-" + std::to_string(getpid())),
          compositor(std::vector<std::uint32_t>{0}, -1, socket.c_str()) {
        if (!compositor.ok()) {
            return;
        }
        setenv("WAYLAND_DISPLAY", socket.c_str(), 1);
        platform = tessera::hal::create_platform(tessera::hal::PlatformDesc{});
        tessera::hal::WindowDesc desc;
        desc.title = "Tessera Wayland file drop";
        desc.width = 320;
        desc.height = 200;
        desc.visible = false;
        window = platform != nullptr ? platform->create_window(desc) : nullptr;
        if (window != nullptr) {
            window->set_input_queue(&queue);
        }
    }

    template<typename Done> bool pump_until(Done done, int attempts = 300) {
        std::array<WindowEvent, 16> events{};
        for (int attempt = 0; attempt < attempts; ++attempt) {
            (void)platform->pump(0.01);
            (void)window->poll_events(events);
            InputEvent event;
            while (queue.pop(event)) {
                if (event.type == InputEventType::FileDragMove ||
                    event.type == InputEventType::FileDragLeave ||
                    event.type == InputEventType::FileDrop) {
                    seen.push_back(event);
                }
            }
            if (done()) {
                return true;
            }
        }
        return false;
    }
    std::vector<InputEvent> take() {
        std::vector<InputEvent> out;
        out.swap(seen);
        return out;
    }
    bool settle() {
        int rounds = 0;
        return pump_until([&] { return ++rounds == 20; });
    }

    std::string socket;
    FakeCompositor compositor;
    std::unique_ptr<tessera::hal::Platform> platform;
    tessera::ui::InputQueue queue;
    std::unique_ptr<tessera::hal::Window> window;
    std::vector<InputEvent> seen;
};

bool only(const std::vector<InputEvent>& events, InputEventType type) {
    return events.size() == 1 && events[0].type == type;
}

void run(Fixture& f) {
    fake_wayland::FakeDataDevice& drag = f.compositor.data_device();
    expect(f.pump_until([&] { return drag.ready(); }), "the data device is bound");
    expect(f.window->supports_file_drop(), "Wayland supports file drop");

    drag.enter("text/uri-list", "", 30, 20);
    expect(f.pump_until([&] { return drag.refused() == 1; }), "refused until a target exists");
    expect(f.take().empty(), "and nothing is reported");
    drag.leave();
    (void)f.settle();

    f.window->set_file_drop_enabled(true);
    drag.enter("text/uri-list", "file:///tmp/a%20b\r\nfile:///tmp/c\r\n", 30, 20);
    expect(f.pump_until([&] { return drag.accepted() == 1 && !f.seen.empty(); }),
           "an offer of files is accepted");
    const auto moved = f.take();
    expect(only(moved, InputEventType::FileDragMove) && moved[0].x == 30.0F && moved[0].y == 20.0F,
           "enter is a move at the surface point");
    drag.motion(40, 25);
    expect(f.pump_until([&] { return !f.seen.empty(); }) &&
               only(f.take(), InputEventType::FileDragMove),
           "motion moves");
    drag.drop();
    drag.leave(); // some compositors send it after the drop
    expect(f.pump_until([&] { return !f.seen.empty(); }), "the drop arrives");
    const auto dropped = f.take();
    expect(only(dropped, InputEventType::FileDrop), "as one drop and no leave");
    if (only(dropped, InputEventType::FileDrop)) {
        const tessera::ui::FileList files = f.queue.take_files(dropped[0].device_id);
        expect(files.paths == std::vector<std::string>{"/tmp/a b", "/tmp/c"} &&
                   files.rejected == 0 && dropped[0].x == 40.0F,
               "with the decoded paths at the last position");
    }
    expect(f.pump_until([&] { return drag.finished() == 1; }), "the source is told it was taken");
    expect(f.pump_until([&] { return drag.destroyed() >= 2; }), "the offers are destroyed");

    drag.enter("text/plain", "x", 1, 1);
    expect(f.pump_until([&] { return drag.refused() == 2; }), "text is not taken");
    drag.leave();
    (void)f.settle();
    expect(f.take().empty(), "nor reported");

    drag.enter("text/uri-list", "file:///a", 1, 1);
    (void)f.pump_until([&] { return !f.seen.empty(); });
    (void)f.take();
    drag.leave();
    expect(f.pump_until([&] { return !f.seen.empty(); }) &&
               only(f.take(), InputEventType::FileDragLeave),
           "leave arrives");

    drag.enter("text/uri-list", std::string(tessera::ui::kMaxUriListBytes + 4096, 'a'), 1, 1);
    (void)f.pump_until([&] { return !f.seen.empty(); });
    (void)f.take();
    drag.drop();
    expect(f.pump_until([&] { return !f.seen.empty(); }), "an over-long payload still ends");
    const auto huge = f.take();
    expect(only(huge, InputEventType::FileDrop) &&
               f.queue.take_files(huge[0].device_id).paths.empty(),
           "with no path");

    // A source that never writes: disabling the target closes the transfer.
    drag.enter("text/uri-list", "", 1, 1, true);
    (void)f.pump_until([&] { return !f.seen.empty(); });
    (void)f.take();
    drag.drop();
    (void)f.settle();
    expect(f.take().empty(), "nothing arrives while the source is silent");
    f.window->set_file_drop_enabled(false);
    expect(f.pump_until([&] { return !f.seen.empty(); }) &&
               only(f.take(), InputEventType::FileDragLeave),
           "disabling ends the drag");
}

} // namespace

int main() {
    // The fake compositor writes into a pipe the client may close early.
    (void)std::signal(SIGPIPE, SIG_IGN);
    setenv("TESSERA_WINDOW_BACKEND", "wayland", 1);
    Fixture f;
    if (f.window == nullptr) {
        expect(false, "window creation");
        return 1;
    }
    run(f);
    f.window->set_input_queue(nullptr);
    return failures == 0 ? 0 : 1;
}
