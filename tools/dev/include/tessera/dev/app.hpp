// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/appfw/service_context.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/timer_queue.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// What an app hands its dev binary (docs/guides/dev-tool.md, "Your C++ in the dev session"): the
// same composition root the shipped app builds, without its window. Only a `<app>_dev` target
// includes this header; the app's own binary never does.
namespace tessera::dev {

// The seams the composition root is built on. The dev session owns them and they outlive the app.
struct AppContext {
    ui::UpdateScheduler& scheduler;
    runtime::CompletionQueue& completions; // drained by the session, on its thread
    runtime::Clock& clock;                 // moved by the session: `advance`, or real time
    runtime::TimerQueue& timers;           // fired on that clock
    std::filesystem::path project;         // also the working directory
};

// What the app's C++ attaches beside what its TSX imports. Relative paths are project-relative.
struct AppStyle {
    std::vector<std::filesystem::path> stylesheets; // in attach order
    std::filesystem::path theme_asset;              // empty: tessera.json `assets.theme`
    std::vector<std::filesystem::path> fonts;       // primary first; empty: the test face
};

// One event that reached a `// bind::<id>` handler: the developer class's member does not run in
// the dev session, so the app answers for it here.
struct NativeEvent {
    std::string_view component;
    std::string_view binding;
    std::string_view value; // the text of a change event, else empty
};

class App {
public:
    App() = default;
    App(const App&) = delete;
    App& operator=(const App&) = delete;
    virtual ~App() = default;

    // Frozen, with every service the screens resolve through `useService`.
    [[nodiscard]] virtual appfw::ServiceContext& services() = 0;
    [[nodiscard]] virtual AppStyle style() {
        return {};
    }
    // The theme of the asset the C++ selects now, or empty. Read after every update.
    [[nodiscard]] virtual std::string theme_id() {
        return {};
    }
    // The frame boundary (a `NavController` publishes its route here).
    virtual void commit() {}
    // True when the event was handled.
    virtual bool native(const NativeEvent& /*event*/) {
        return false;
    }
};

// Defined by the app's dev source (`dev/dev_app.cpp`). Null with `error` set when it cannot build.
[[nodiscard]] std::unique_ptr<App> make_app(const AppContext& context, std::string& error);

using AppFactory = std::unique_ptr<App> (*)(const AppContext& context, std::string& error);

} // namespace tessera::dev
