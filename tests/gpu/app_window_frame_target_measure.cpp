// SPDX-License-Identifier: MIT
//
// ADR-083 measurement gate on the real window path (follow-up 8). A tool, not a test: it opens a
// window over an app-like page (240 rounded cards, each with a line of text, like a notes list) and
// drives four scenes, once per `runtime.frameTarget` mode (off, hybrid, always):
//
//   caret   - a 2x18 caret toggles every frame: the smallest partial frame;
//   typing  - one card's line of text changes every frame;
//   full    - the page background changes every frame: a full redraw (the list-scroll stand-in);
//   panel   - a 120x120 panel over the page changes color: one mid-size region.
//
// Every scene presents --frames frames after a warmup and reports, per mode, the median and p95 of
// the GPU timestamp interval (WindowFrameStats::last_gpu_frame_time_ms), the median CPU time of one
// pump, and how the frames went (through the frame target, partial, damage-only composites, the
// retention verdict). Options: --width/--height (logical px, default 1280x720), --frames (240),
// --vsync 0|1 (0), --hidden. Pick the GPU with the loader (VK_LOADER_DEVICE_ID_FILTER).

#include "tessera/app/window.hpp"
#include "tessera/runtime/config.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif

namespace {

namespace ui = tessera::ui;
using tessera::FrameTargetMode;
using tessera::app::WindowFrameStats;
using tessera::app::WindowHost;

constexpr std::uint32_t kCards = 240;
constexpr std::uint32_t kWarmup = 30;
constexpr std::uint32_t kMaxPumps = 200;

struct Options {
    std::uint32_t width = 1280;
    std::uint32_t height = 720;
    std::uint32_t frames = 240;
    bool vsync = false;
    bool hidden = false;
};

Options parse(int argc, char** argv) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        const bool has_value = i + 1 < argc;
        if (arg == "--width" && has_value) {
            options.width = static_cast<std::uint32_t>(std::atoi(argv[++i]));
        } else if (arg == "--height" && has_value) {
            options.height = static_cast<std::uint32_t>(std::atoi(argv[++i]));
        } else if (arg == "--frames" && has_value) {
            options.frames = static_cast<std::uint32_t>(std::max(1, std::atoi(argv[++i])));
        } else if (arg == "--vsync" && has_value) {
            options.vsync = std::atoi(argv[++i]) != 0;
        } else if (arg == "--hidden") {
            options.hidden = true;
        }
    }
    return options;
}

void set_text(ui::Node& node, std::string text) {
    ui::PaintData data;
    data.kind = ui::PaintKind::Text;
    data.text = std::move(text);
    node.set_paint_data(std::move(data));
}

struct Page {
    Page() {
        root.set_inline_style_text("flex-direction", "row");
        root.set_inline_style_text("flex-wrap", "wrap");
        root.set_inline_style_text("padding", "8px");
        root.set_inline_style_text("background-color", "#f4f5f7");
        std::int64_t id = 10;
        for (std::uint32_t i = 0; i < kCards; ++i) {
            ui::Node& card = root.add_child(std::make_unique<ui::Node>(id++));
            card.set_element_kind("View");
            card.set_class_name("card");
            ui::Node& label = card.add_child(std::make_unique<ui::Node>(id++));
            label.set_element_kind("Text");
            set_text(label, "Note " + std::to_string(i) + " - groceries");
            if (i == 0) {
                typed = &label;
            }
        }
        caret = &root.add_child(std::make_unique<ui::Node>(id++));
        caret->set_element_kind("View");
        caret->set_class_name("caret");
        spin = &root.add_child(std::make_unique<ui::Node>(id++));
        spin->set_element_kind("View");
        spin->set_class_name("spin");
    }

    ui::Node root{1};
    ui::Node* typed = nullptr;
    ui::Node* caret = nullptr;
    ui::Node* spin = nullptr;
};

constexpr const char* kSheet = R"(
.card { width: 150px; height: 56px; margin: 4px; padding: 8px; border-radius: 8px;
        background-color: #ffffff; border: 1px solid #d0d4da; }
Text { font-size: 13px; color: #202124; }
.caret { position: absolute; left: 24px; top: 24px; width: 2px; height: 18px;
         background-color: #202124; }
.spin { position: absolute; left: 300px; top: 160px; width: 120px; height: 120px;
        border-radius: 12px; background-color: #4285f4; }
)";

enum class Scene : std::uint8_t { Caret, Typing, Full, Panel };
constexpr const char* kSceneNames[] = {"caret", "typing", "full", "panel"};
constexpr const char* kModeNames[] = {"off", "hybrid", "always"};

void step(Page& page, Scene scene, std::uint32_t frame) {
    switch (scene) {
    case Scene::Caret:
        page.caret->set_inline_style_text("background-color",
                                          frame % 2 == 0 ? "#202124" : "#ffffff");
        break;
    case Scene::Typing:
        set_text(*page.typed, "Note 0 - " + std::string(1 + frame % 16, 'x'));
        break;
    case Scene::Full:
        page.root.set_inline_style_text("background-color", frame % 2 == 0 ? "#f4f5f7" : "#eef0f3");
        break;
    case Scene::Panel:
        page.spin->set_inline_style_text("background-color",
                                         frame % 2 == 0 ? "#4285f4" : "#34a853");
        break;
    }
}

double percentile(std::vector<double> values, double fraction) {
    if (values.empty()) {
        return 0.0;
    }
    std::sort(values.begin(), values.end());
    const auto index = static_cast<std::size_t>(fraction * static_cast<double>(values.size() - 1));
    return values[index];
}

// Presents one frame of `scene`; returns the CPU ms of the pumps it took, or a negative value when
// nothing presented.
double present_one(WindowHost& host, Page& page, Scene scene, std::uint32_t frame) {
    const std::uint32_t before = host.stats().presented;
    step(page, scene, frame);
    const auto start = std::chrono::steady_clock::now();
    for (std::uint32_t pump = 0; pump < kMaxPumps; ++pump) {
        (void)host.pump_once();
        if (host.stats().presented > before) {
            const std::chrono::duration<double, std::milli> spent =
                std::chrono::steady_clock::now() - start;
            return spent.count();
        }
    }
    return -1.0;
}

void run_mode(FrameTargetMode mode, const Options& options) {
    Page page;
    tessera::app::WindowOptions window;
    window.title = "Tessera frame target measure";
    window.width = options.width;
    window.height = options.height;
    window.visible = !options.hidden;
    window.vsync = options.vsync;
    window.font_path = TESSERA_TEST_FONT;
    window.blocking_font_load = true;
    window.runtime.frame_target = mode;
    window.runtime.adaptive_quality = false; // keep every frame at full quality
    WindowHost host(page.root, ui::style::compile_stylesheet(kSheet), window);
    if (!host.available()) {
        std::printf("skipped: no window backend or presentation surface\n");
        return;
    }
    const WindowFrameStats& stats = host.stats();
    for (std::uint32_t scene_index = 0; scene_index < 4; ++scene_index) {
        const auto scene = static_cast<Scene>(scene_index);
        std::uint32_t frame = 0;
        for (std::uint32_t warm = 0; warm < kWarmup; ++warm) {
            (void)present_one(host, page, scene, frame++);
        }
        const WindowFrameStats start = stats;
        std::vector<double> gpu;
        std::vector<double> cpu;
        gpu.reserve(options.frames);
        cpu.reserve(options.frames);
        for (std::uint32_t measured = 0; measured < options.frames; ++measured) {
            const double spent = present_one(host, page, scene, frame++);
            if (spent >= 0.0) {
                cpu.push_back(spent);
                gpu.push_back(stats.last_gpu_frame_time_ms);
            }
        }
        std::printf("%-6s %-6s %5ux%-5u gpu_p50=%.3f gpu_p95=%.3f cpu_p50=%.3f frames=%zu "
                    "target=%u partial=%u damage_copies=%u probes=%u retention=%d full_repaints=%u "
                    "painted=%u\n",
                    kModeNames[static_cast<int>(mode)], kSceneNames[scene_index],
                    stats.present_extent.width, stats.present_extent.height, percentile(gpu, 0.5),
                    percentile(gpu, 0.95), percentile(cpu, 0.5), gpu.size(),
                    stats.frame_target_frames - start.frame_target_frames,
                    stats.frame_target_partial_frames - start.frame_target_partial_frames,
                    stats.frame_target_damage_copies - start.frame_target_damage_copies,
                    stats.frame_target_canary_probes,
                    static_cast<int>(stats.frame_target_retention),
                    stats.full_repaints - start.full_repaints, stats.frames - start.frames);
        std::fflush(stdout);
    }
}

} // namespace

int main(int argc, char** argv) {
    const Options options = parse(argc, argv);
    for (const FrameTargetMode mode :
         {FrameTargetMode::Off, FrameTargetMode::Hybrid, FrameTargetMode::Always}) {
        run_mode(mode, options);
    }
    return 0;
}
