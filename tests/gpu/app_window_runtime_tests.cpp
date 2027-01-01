// SPDX-License-Identifier: MIT
//
// The app runtime on the window path (issue #1238): its frame hooks run once per iteration, a
// completion posted from an I/O worker is delivered by the window loop, and teardown is clean.
// Skips when the platform has no window backend or presentation surface.

#include "tessera/app/app_runtime.hpp"
#include "tessera/appfw/storage.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <chrono>
#include <expected>
#include <filesystem>
#include <string>
#include <thread>
#include <utility>

#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif

namespace {

struct Route {
    int commits = 0;
    bool commit() {
        ++commits;
        return false;
    }
};

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_window_runtime: " << message << "\n";
    }
    return condition;
}

} // namespace

int main() {
    tessera::ui::Node root(1);
    tessera::app::WindowDeviceOptions device_options;
    device_options.font_path = TESSERA_TEST_FONT;
    device_options.blocking_font_load = true;
    device_options.app_name = "tessera-app-runtime-test";
    tessera::app::AppRuntime runtime(device_options);
    tessera::app::WindowOptions options;
    options.title = "Tessera app runtime";
    options.width = 240;
    options.height = 160;
    options.visible = false;
    options.font_path = TESSERA_TEST_FONT;
    options.blocking_font_load = true;
    tessera::app::WindowHost host(root, tessera::ui::style::compile_stylesheet("View { }"), options,
                                  runtime.device());
    // Needs no window: the runtime's store saves and loads through its own completion queue.
    {
        const auto dir = std::filesystem::current_path() / "app-runtime-storage-test" / "nested";
        std::filesystem::remove_all(dir.parent_path());
        tessera::appfw::StorageConfig config;
        config.root = dir.generic_string();
        tessera::appfw::Storage& storage = runtime.open_storage(config);
        if (!expect(std::filesystem::is_directory(dir), "the store's root is created")) {
            return 5;
        }
        std::string loaded;
        const auto load = [&](std::expected<void, tessera::appfw::StorageError> saved) {
            if (saved) {
                (void)storage.load("note", {}, [&loaded](auto value) {
                    loaded = value ? value->data : std::string("error");
                });
            }
        };
        if (!expect(storage.save("note", "kept", {}, load), "the save is accepted")) {
            return 6;
        }
        for (int attempt = 0; attempt < 2000 && loaded.empty(); ++attempt) {
            (void)runtime.completions().run(16);
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        if (!expect(loaded == "kept", "the saved entry loads back on the UI thread")) {
            return 7;
        }
        std::filesystem::remove_all(dir.parent_path());
    }

    if (!runtime.available() || !host.available()) {
        tessera::testing::out()
            << "app_window_runtime: skipped (no window backend or presentation surface)\n";
        return 0;
    }

    runtime.attach(host);
    Route route;
    const auto id = runtime.commit_each_frame(route);
    (void)host.run(2);
    if (!expect(route.commits >= 2, "the commit runs once per iteration")) {
        return 1;
    }

    bool delivered = false;
    tessera::runtime::IoTask task;
    task.work = [] {};
    task.completion = [&delivered] { delivered = true; };
    const bool posted = runtime.io().post(std::move(task));
    if (!expect(posted, "the I/O worker accepts a job")) {
        return 2;
    }
    for (int attempt = 0; attempt < 500 && !delivered; ++attempt) {
        (void)host.pump_once();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    if (!expect(delivered, "the window loop drains the runtime's completion queue")) {
        return 3;
    }

    runtime.remove_frame_hook(id);
    const int before = route.commits;
    (void)host.pump_once();
    if (!expect(route.commits == before, "a removed hook is not called")) {
        return 4;
    }
    runtime.shutdown();
    runtime.shutdown();
    tessera::testing::out() << "app_window_runtime: ok\n";
    return 0;
}
