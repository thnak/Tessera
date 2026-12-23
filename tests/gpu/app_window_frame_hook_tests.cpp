// SPDX-License-Identifier: MIT
//
// The frame-boundary hook of the window driver (#1225): `set_frame_hook` runs once per driver
// iteration, after input dispatch, in `run()` and in `pump_once()`, is independent of the input
// hook, and stops when cleared. Skips when the platform has no window backend or presentation
// surface.

#include "tessera/app/window.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif

namespace {

struct Counter {
    int calls = 0;
};

void count(void* user) {
    ++static_cast<Counter*>(user)->calls;
}

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_window_frame_hook: " << message << "\n";
    }
    return condition;
}

} // namespace

int main() {
    tessera::ui::Node root(1);
    tessera::app::WindowOptions options;
    options.title = "Tessera app-window frame hook";
    options.width = 240;
    options.height = 160;
    options.visible = false;
    options.font_path = TESSERA_TEST_FONT;
    options.blocking_font_load = true;
    tessera::app::WindowHost host(root, tessera::ui::style::compile_stylesheet("View { }"),
                                  options);
    if (!host.available()) {
        tessera::testing::out()
            << "app_window_frame_hook: skipped (no window backend or presentation surface)\n";
        return 0;
    }

    Counter counter;
    host.set_frame_hook(&count, &counter);
    (void)host.run(2);
    if (!expect(counter.calls >= 2, "run() calls the hook at least once per presented frame")) {
        return 1;
    }

    const int after_run = counter.calls;
    (void)host.pump_once();
    (void)host.pump_once();
    if (!expect(counter.calls == after_run + 2, "pump_once() calls the hook once per iteration")) {
        return 2;
    }

    host.set_frame_hook(nullptr);
    (void)host.pump_once();
    if (!expect(counter.calls == after_run + 2, "a cleared hook is not called")) {
        return 3;
    }
    tessera::testing::out() << "app_window_frame_hook: ok\n";
    return 0;
}
