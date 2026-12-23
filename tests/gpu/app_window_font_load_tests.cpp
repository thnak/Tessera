// SPDX-License-Identifier: MIT
//
// Issue #1859 (ADR-147 decision 4): faces named by a path are read off the UI thread and the window
// holds its first frame until they land. A `ManualIoExecutor` drives the load by hand: nothing is
// laid out or presented before the completion, input and timers keep running, the first frame
// matches a window that loaded on the caller's thread, a failed load throws from the driver, and a
// window closed during a load shuts down. The last cases use the real worker and `run`. Skips
// without a window backend or presentation surface.

#include "tessera/app/window.hpp"
#include "tessera/app/window_device.hpp"
#include "tessera/appfw/timer_host.hpp"
#include "tessera/hal/platform.hpp"
#include "tessera/runtime/manual_io_executor.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/input.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <chrono>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif

namespace {

using tessera::app::WindowDevice;
using tessera::app::WindowDeviceOptions;
using tessera::app::WindowHost;
using tessera::app::WindowOptions;
using tessera::runtime::ManualIoExecutor;
using tessera::ui::Node;

constexpr const char* kMissing = "/nonexistent/tessera-font.ttf";

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_window_font_load: " << message << "\n";
    }
    return condition;
}

// A column holding one content-sized line, so its width comes from the measuring face.
struct Scene {
    Node root{1};
    Node* text = nullptr;

    Scene() {
        root.set_element_kind("View");
        text = &root.add_child(std::make_unique<Node>(2));
        text->set_element_kind("Text");
        tessera::ui::PaintData data;
        data.kind = tessera::ui::PaintKind::Text;
        data.text = "Measured with the real face, not a placeholder";
        text->set_paint_data(std::move(data));
    }
};

tessera::ui::style::CompiledStyleSheet sheet() {
    return tessera::ui::style::compile_stylesheet(
        "View { display: flex; flex-direction: column; align-items: flex-start; }"
        "Text { font-size: 17px; color: #ffffff; }");
}

WindowOptions window_options() {
    WindowOptions options;
    options.title = "Tessera app-window font load";
    options.width = 480;
    options.height = 160;
    options.visible = false;
    return options;
}

WindowDeviceOptions device_options(ManualIoExecutor& executor, const char* path) {
    WindowDeviceOptions options;
    options.network_images = false;
    options.font_path = path;
    options.font_executor = &executor;
    return options;
}

// The text box of a window whose face was loaded on the caller's thread.
float reference_width() {
    Scene scene;
    WindowOptions options = window_options();
    options.font_path = TESSERA_TEST_FONT;
    options.blocking_font_load = true;
    WindowHost host(scene.root, sheet(), std::move(options));
    if (!host.available() || !host.pump_once()) {
        return 0.0f;
    }
    return scene.text->world_bounds().width;
}

bool first_frame_waits_for_the_faces(float expected_width) {
    ManualIoExecutor executor(2);
    WindowDevice group(device_options(executor, TESSERA_TEST_FONT));
    Scene scene;
    WindowHost host(scene.root, sheet(), window_options(), group);
    if (!expect(host.available(), "the window opens while its face is unread") ||
        !expect(executor.pending_work() == 1, "the read is queued, not run by the caller")) {
        return false;
    }

    int timer_fires = 0;
    tessera::appfw::TimerSlot timer;
    (void)group.timer_host().arm_timeout(timer, 0.0, [&timer_fires] { ++timer_fires; });
    tessera::ui::InputEvent key;
    key.type = tessera::ui::InputEventType::KeyDown;
    key.key = tessera::ui::key::kTab;
    host.post_input(key);
    for (int iteration = 0; iteration < 5; ++iteration) {
        if (!expect(!host.pump_once(), "no frame before the face is in")) {
            return false;
        }
    }
    if (!expect(host.stats().frames == 0 && host.stats().presented == 0, "nothing was presented") ||
        !expect(scene.text->world_bounds().width <= 0.0f, "nothing was laid out") ||
        !expect(host.stats().input_events >= 1, "input is handled while waiting") ||
        !expect(timer_fires == 1, "timers run while waiting") ||
        !expect(group.next_wait_seconds() > 0.05, "a waiting group parks instead of spinning")) {
        return false;
    }

    (void)executor.run_one(); // the worker's half: the read
    if (!expect(!host.pump_once(), "a read without its completion presents nothing")) {
        return false;
    }
    (void)executor.run_completion_one();
    if (!expect(host.pump_once(), "the next iteration presents the first frame") ||
        !expect(host.stats().presented == 1 && host.stats().full_repaints == 1,
                "that frame is one full repaint")) {
        return false;
    }
    return expect(scene.text->world_bounds().width == expected_width,
                  "the first frame is laid out with the real face") &&
           expect(!host.pump_once(), "the settled window idles afterwards");
}

// The group loop parks while the load is pending: a timer ends it after many park periods.
bool the_group_run_does_not_spin() {
    ManualIoExecutor executor(2);
    WindowDevice group(device_options(executor, TESSERA_TEST_FONT));
    Scene scene;
    WindowHost host(scene.root, sheet(), window_options(), group);
    tessera::appfw::TimerSlot stop;
    (void)group.timer_host().arm_timeout(stop, 600.0, [&group] { group.request_stop(); });
    const WindowDevice::RunStats stats = group.run_windows();
    return expect(stats.stopped && stats.presented == 0, "the waiting run presented nothing") &&
           expect(stats.iterations < 40, "the waiting run did not busy loop");
}

template<typename Call> bool throws_naming_the_face(Call&& call, const char* message) {
    try {
        call();
    } catch (const std::runtime_error& error) {
        const std::string_view what = error.what();
        return expect(what.find("failed to load font") != std::string_view::npos &&
                          what.find(kMissing) != std::string_view::npos,
                      message);
    }
    return expect(false, message);
}

// Inside a blocking run the load is finished by a timer, in the middle of a park: the run must
// wake into the first frame, or end with the error, without waiting for any other event.
bool a_run_resumes_when_the_load_lands(const char* path, float expected_width) {
    ManualIoExecutor executor(2);
    WindowDevice group(device_options(executor, path));
    Scene scene;
    WindowHost host(scene.root, sheet(), window_options(), group);
    tessera::appfw::TimerSlot load;
    (void)group.timer_host().arm_timeout(load, 100.0, [&executor] {
        (void)executor.run_one();
        (void)executor.run_completion_one();
    });
    tessera::appfw::TimerSlot stop;
    (void)group.timer_host().arm_timeout(stop, 20000.0, [&group] { group.request_stop(); });
    if (std::string_view(path) == kMissing) {
        return throws_naming_the_face([&group] { (void)group.run_windows(); },
                                      "run_windows ends and throws the load's error");
    }
    const WindowDevice::RunStats stats = group.run_windows(1);
    return expect(!stats.stopped && stats.presented == 1, "the run presented the first frame") &&
           expect(scene.text->world_bounds().width == expected_width, "with the real face");
}

bool a_failed_load_is_reported() {
    ManualIoExecutor executor(2);
    WindowDevice group(device_options(executor, kMissing));
    Scene scene;
    WindowHost host(scene.root, sheet(), window_options(), group);
    (void)host.pump_once();
    (void)executor.run_one();
    (void)executor.run_completion_one();
    if (!throws_naming_the_face([&host] { (void)host.pump_once(); },
                                "pump_once throws the load's error") ||
        !expect(!host.available() && !host.pump_once() && host.stats().presented == 0,
                "the window is unavailable afterwards and reports once")) {
        return false;
    }
    // A later window of the same group fails in its constructor.
    Scene second;
    return throws_naming_the_face(
        [&] { const WindowHost later(second.root, sheet(), window_options(), group); },
        "a later window of the group throws at construction");
}

bool close_during_a_load() {
    ManualIoExecutor executor(2);
    {
        WindowDevice group(device_options(executor, TESSERA_TEST_FONT));
        Scene scene;
        WindowHost host(scene.root, sheet(), window_options(), group);
        (void)host.pump_once();
    }
    // The abandoned job runs after its group: it must touch nothing that died.
    (void)executor.run_one();
    (void)executor.run_completion_one();
    // The same with the real worker, mid-read or not.
    for (int attempt = 0; attempt < 4; ++attempt) {
        Scene scene;
        WindowOptions options = window_options();
        options.font_path = TESSERA_TEST_FONT;
        const auto start = std::chrono::steady_clock::now();
        {
            const WindowHost host(scene.root, sheet(), std::move(options));
        }
        if (!expect(std::chrono::steady_clock::now() - start < std::chrono::seconds(20),
                    "closing during a load returns")) {
            return false;
        }
    }
    return true;
}

bool run_wakes_on_the_real_worker(float expected_width) {
    {
        Scene scene;
        WindowOptions options = window_options();
        options.font_path = TESSERA_TEST_FONT;
        WindowHost host(scene.root, sheet(), std::move(options));
        const tessera::app::WindowFrameStats stats = host.run(2);
        if (!expect(stats.presented >= 2, "run() presents once the face lands") ||
            !expect(scene.text->world_bounds().width == expected_width, "with the real face")) {
            return false;
        }
    }
    Scene scene;
    WindowOptions options = window_options();
    options.font_path = kMissing;
    WindowHost host(scene.root, sheet(), std::move(options));
    return throws_naming_the_face([&host] { (void)host.run(); }, "run() throws the load's error");
}

} // namespace

int main() {
    // Held for the whole run: an X server without -noreset (xvfb-run's default) resets when its
    // last client leaves and refuses the next connection meanwhile, so a later window would not
    // open.
    const std::unique_ptr<tessera::hal::Platform> display_hold = tessera::hal::create_platform();
    const float width = reference_width();
    if (width <= 0.0f) {
        tessera::testing::out()
            << "app_window_font_load: skipped (no window backend or presentation surface)\n";
        return 0;
    }
    if (!first_frame_waits_for_the_faces(width) || !the_group_run_does_not_spin() ||
        !a_run_resumes_when_the_load_lands(TESSERA_TEST_FONT, width) ||
        !a_run_resumes_when_the_load_lands(kMissing, width) || !a_failed_load_is_reported() ||
        !close_during_a_load() || !run_wakes_on_the_real_worker(width)) {
        return 1;
    }
    tessera::testing::out() << "app_window_font_load: ok\n";
    return 0;
}
