// SPDX-License-Identifier: MIT
// Shared driver for the Tessera benchmark apps (docs/design/benchmark-vs-qt.md): the same flags and
// the same one-line JSON schema as the Qt Quick references in tools/bench/qt. A scene supplies its
// nodes, a stylesheet and a per-frame tick; this header opens the window, runs a bounded number of
// forced frames and reports.
#pragma once

#include "tessera/app/behavior_host.hpp"
#include "tessera/app/bench_report.hpp"
#include "tessera/app/window.hpp"
#include "tessera/hal/timer/steady_time.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>

#ifndef TESSERA_BENCH_FONT
#define TESSERA_BENCH_FONT "tests/fixtures/fonts/NotoSans-Regular.ttf"
#endif

namespace tessera_bench {

inline constexpr std::uint32_t kWidth = 800;
inline constexpr std::uint32_t kHeight = 600;

struct Options {
    int frames =
        300; // measured frames; warmup (kBenchWarmupFrames) and the first present come on top
    bool vsync = true;
    bool hidden = false;
    std::string out = "-"; // "-" = stdout, like the Qt apps
    std::string font = TESSERA_BENCH_FONT;
};

inline Options parse_options(int argc, char** argv) {
    Options options;
    for (int i = 1; i + 1 < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--frames") {
            options.frames = std::max(1, std::atoi(argv[++i]));
        } else if (arg == "--bench-out") {
            options.out = argv[++i];
        } else if (arg == "--font") {
            options.font = argv[++i];
        } else if (arg == "--vsync") {
            options.vsync = std::atoi(argv[++i]) != 0;
        }
    }
    for (int i = 1; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--hidden") {
            options.hidden = true;
        }
    }
    return options;
}

// Runs `root` in a window and prints the report. `main_start` is hal::steady_now_seconds() taken
// at the top of main. Exit codes: 0 ok, 1 no frame rendered, 4 report not written.
//
// `component` is the generated component built into `root` when the scene has one: its behaviors
// (a library Button's `usePressFeedback`, a `useHotkeys` callback) are inert in a window until
// bound (issue #1200), so the run binds it like every other host. The default (no component) is a
// plain node scene with nothing to bind.
struct NoComponent {};

template<class Component = NoComponent>
inline int run(std::string_view app, const Options& options, double main_start,
               tessera::ui::Node& root, tessera::ui::style::CompiledStyleSheet sheet,
               tessera::ui::UpdateScheduler& scheduler, Component* component = nullptr) {
    tessera::app::WindowOptions window;
    window.title = std::string(app);
    window.width = kWidth;
    window.height = kHeight;
    window.vsync = options.vsync;
    window.visible = !options.hidden;
    window.font_path = options.font;
    tessera::app::WindowHost host(root, std::move(sheet), window, &scheduler);
    if (!host.available()) {
        std::cout << app << ": skipped (no window backend or presentation surface)\n";
        return 0;
    }
    (void)component;
    std::optional<tessera::app::BehaviorBinding<Component>> behaviors;
    if constexpr (!std::is_same_v<Component, NoComponent>) {
        if (component != nullptr) {
            behaviors.emplace(host, *component);
        }
    }
    const auto total =
        static_cast<std::uint32_t>(options.frames) + tessera::app::kBenchWarmupFrames + 1;
    const tessera::app::WindowFrameStats stats = host.run(total);
    if (stats.frames == 0) {
        std::cerr << app << ": no frame was rendered\n";
        return 1;
    }
    const std::string json =
        tessera::app::format_bench_json(app, stats, tessera::app::kBenchWarmupFrames, main_start);
    return tessera::app::write_bench_report(options.out, json) ? 0 : 4;
}

} // namespace tessera_bench
