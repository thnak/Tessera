// SPDX-License-Identifier: MIT
//
// Window-level halves of issue #1859. UI-thread watchdog wiring: the threshold on WindowOptions /
// WindowDeviceOptions reaches the group watchdog, and a direct group pump brackets itself as one
// UI tick. A group counts what an abandoned shutdown left behind into its diagnostics, and a window
// whose faces come from memory opens and pumps without reading a font file. Null backend so no GPU
// or display is needed.

#include "tessera/app/window.hpp"
#include "tessera/app/window_device.hpp"
#include "tessera/diagnostics/metrics.hpp"
#include "tessera/diagnostics/ui_thread_watchdog.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/worker_executor.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cmath>
#include <cstdint>
#include <fstream>
#include <future>
#include <iterator>
#include <string_view>
#include <vector>

namespace {

using tessera::app::WindowDevice;
using tessera::app::WindowDeviceOptions;
using tessera::app::WindowHost;
using tessera::app::WindowOptions;
using tessera::diagnostics::MetricsRegistry;
using tessera::diagnostics::UiThreadWatchdog;
using tessera::rendering::rhi::Backend;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_window_watchdog: " << message << "\n";
    }
    return condition;
}

bool near(double actual, double expected) {
    return std::fabs(actual - expected) <= 1.0e-9;
}

std::uint64_t metric(const MetricsRegistry& metrics, std::string_view name) {
    for (const auto& value : metrics.snapshot()) {
        if (value.name == name) {
            return value.value;
        }
    }
    return ~std::uint64_t{0};
}

// One stuck worker with one queued task, abandoned while the group is alive.
bool abandoned_shutdown_is_counted() {
    MetricsRegistry metrics;
    WindowDeviceOptions options;
    options.backend = Backend::Null;
    options.network_images = false;
    options.metrics = &metrics;
    std::promise<void> release;
    std::promise<void> finished;
    {
        const WindowDevice group(options);
        tessera::runtime::CompletionQueue completions(4);
        tessera::runtime::WorkerExecutor executor(completions, {1, 4, 0.0});
        std::promise<void> started;
        (void)executor.post([&started, &finished, wait = release.get_future().share()] {
            started.set_value();
            wait.wait();
            finished.set_value();
        });
        started.get_future().wait();
        (void)executor.post([] {});
        (void)executor.shutdown();
    }
    release.set_value();
    finished.get_future().wait();
    return expect(metric(metrics, "io.shutdown.abandoned_workers") == 1,
                  "the group counts the abandoned worker") &&
           expect(metric(metrics, "io.shutdown.abandoned_tasks") == 1,
                  "the group counts the dropped task");
}

bool embedded_faces_need_no_file() {
    std::ifstream stream(TESSERA_TEST_FONT, std::ios::binary);
    const std::vector<char> raw((std::istreambuf_iterator<char>(stream)),
                                std::istreambuf_iterator<char>());
    const std::vector<std::uint8_t> bytes(raw.begin(), raw.end());
    if (!expect(!bytes.empty(), "the test font was read by the test itself")) {
        return false;
    }
    WindowDeviceOptions device_options;
    device_options.backend = Backend::Null;
    device_options.network_images = false;
    WindowDevice group(device_options);
    if (!group.available()) {
        tessera::testing::out() << "app_window_watchdog: skipped (no null device)\n";
        return true;
    }
    tessera::ui::Node root;
    WindowOptions options;
    options.visible = false;
    options.font_data = {bytes, bytes};
    // Any read of a path would fail construction, so success proves the paths were not touched.
    options.font_path = "/nonexistent/primary.ttf";
    options.extra_font_paths = {"/nonexistent/bold.ttf"};
    try {
        WindowHost host(root, tessera::ui::style::compile_stylesheet(""), std::move(options),
                        group);
        if (!host.available()) {
            tessera::testing::out() << "app_window_watchdog: skipped (no window)\n";
            return true;
        }
        (void)host.pump_once();
    } catch (const std::exception& error) {
        tessera::testing::err() << "app_window_watchdog: " << error.what() << "\n";
        return false;
    }
    return true;
}

} // namespace

int main() {
    const bool counted = abandoned_shutdown_is_counted();
    const bool embedded = embedded_faces_need_no_file();
    bool ok = counted && embedded &&
              expect(near(WindowOptions{}.ui_stall_threshold_seconds, 0.5),
                     "WindowOptions defaults the watchdog threshold to 0.5 s") &&
              expect(near(WindowDeviceOptions{}.ui_stall_threshold_seconds, 0.5),
                     "WindowDeviceOptions defaults the watchdog threshold to 0.5 s");

    WindowDeviceOptions options;
    options.backend = Backend::Null;
    options.network_images = false;
    options.ui_stall_threshold_seconds = 0.25;
    WindowDevice group(options);
    if (!group.available()) {
        tessera::testing::out() << "app_window_watchdog: skipped (no null device)\n";
        return ok ? 0 : 1;
    }
    UiThreadWatchdog* const watchdog = group.ui_thread_watchdog();
    ok = expect(watchdog != nullptr, "the group exposes its UI-thread watchdog") &&
         expect(watchdog != nullptr && near(watchdog->config().stall_threshold_seconds, 0.25),
                "the device option reaches the watchdog threshold") &&
         ok;
    if (watchdog == nullptr) {
        return 1;
    }

    const std::uint64_t before = watchdog->stats().beats;
    (void)group.pump_windows_once();
    ok = expect(watchdog->stats().beats == before + 1,
                "a direct group pump counts as one UI tick without double beats") &&
         ok;
    (void)group.pump_windows_once();
    ok =
        expect(watchdog->stats().beats == before + 2, "each direct group pump adds one beat") && ok;

    if (!ok) {
        tessera::testing::err() << "app_window_watchdog: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "app_window_watchdog: ok\n";
    return 0;
}
