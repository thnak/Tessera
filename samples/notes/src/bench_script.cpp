// SPDX-License-Identifier: MIT
#include "bench_script.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "tessera/harness/image_compare.hpp"

namespace notes {
namespace {

using tessera::ui::InputEvent;
using tessera::ui::InputEventType;

constexpr std::uint32_t kMaxPumps = 200;
// `all` runs the first three. `theme` flips the whole window between light and dark on every frame
// (a strobe, a full repaint each time), so it only runs when asked for by name.
constexpr const char* kSceneNames[] = {"cursor", "sort", "typing", "theme"};
constexpr std::size_t kAllScenes = 3;

InputEvent pointer(InputEventType type, float x, float y) {
    InputEvent event;
    event.type = type;
    event.x = x;
    event.y = y;
    event.pointer_kind = tessera::ui::PointerKind::Mouse;
    event.is_primary = true;
    return event;
}

// One change of `scene`; the same service calls and input a user would produce.
void step(tessera::app::WindowHost& host, tessera::ui::Node& scene_root, AppRoot& root,
          std::string_view scene, std::uint32_t frame) {
    NotesService& notes = root.notes();
    if (scene == "cursor") {
        notes.move(frame % 2 == 0 ? 1 : -1);
    } else if (scene == "sort") {
        notes.sort_by(frame % 2 == 0 ? "created" : "updated");
    } else if (scene == "typing") {
        notes.edit_body(std::string("typed ") + std::string(1 + frame % 40, 'x'));
    } else if (scene == "theme") {
        root.ui().setDark(frame % 2 == 0);
    }
}

double percentile(std::vector<double> values, double fraction) {
    if (values.empty()) {
        return 0.0;
    }
    std::sort(values.begin(), values.end());
    return values[static_cast<std::size_t>(fraction * static_cast<double>(values.size() - 1))];
}

// Presents one frame; the CPU ms of the pumps it took, or -1 when nothing presented.
double present_one(tessera::app::WindowHost& host, tessera::ui::Node& scene_root,
                   tessera::ui::UpdateScheduler& scheduler, AppRoot& root, std::string_view scene,
                   std::uint32_t frame) {
    const std::uint32_t before = host.stats().presented;
    step(host, scene_root, root, scene, frame);
    (void)scheduler.flush();
    const auto start = std::chrono::steady_clock::now();
    for (std::uint32_t pump = 0; pump < kMaxPumps; ++pump) {
        (void)host.pump_once();
        if (host.stats().presented > before) {
            return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() -
                                                             start)
                .count();
        }
    }
    return -1.0;
}

void run_scene(tessera::app::WindowHost& host, tessera::ui::Node& scene_root, AppRoot& root,
               tessera::ui::UpdateScheduler& scheduler, std::string_view scene,
               const BenchScriptOptions& options) {
    const tessera::app::WindowFrameStats& stats = host.stats();
    std::uint32_t frame = 0;
    if (scene == "typing") {
        const auto& ids = root.notes().visible_ids();
        if (!ids.empty()) {
            root.notes().open(ids.front());
            (void)scheduler.flush();
        }
    }
    for (std::uint32_t warm = 0; warm < options.warmup; ++warm) {
        (void)present_one(host, scene_root, scheduler, root, scene, frame++);
    }
    const tessera::app::WindowFrameStats start = stats;
    std::vector<double> gpu;
    std::vector<double> cpu;
    std::vector<double> style;
    std::vector<double> layout;
    std::vector<double> paint;
    std::vector<double> record;
    std::vector<double> submit;
    for (std::uint32_t measured = 0; measured < options.frames; ++measured) {
        const double spent = present_one(host, scene_root, scheduler, root, scene, frame++);
        if (spent >= 0.0) {
            cpu.push_back(spent);
            gpu.push_back(stats.last_gpu_frame_time_ms);
            // UI-thread stage split recorded by AppHost::end_frame (issue #1855): style, layout,
            // paint, command-list record and asynchronous submit.
            const auto& stages = host.host().frame_diagnostics().last();
            style.push_back(stages.style_ms);
            layout.push_back(stages.layout_ms);
            paint.push_back(stages.paint_ms);
            record.push_back(stages.record_ms);
            submit.push_back(stages.submit_ms);
        }
    }
    std::printf("%-8s %-6s gpu_p50=%.3f gpu_p95=%.3f cpu_p50=%.3f presented=%zu/%u target=%u "
                "partial=%u damage_copies=%u retention=%d full_repaints=%u\n",
                options.mode_label.c_str(), std::string(scene).c_str(), percentile(gpu, 0.5),
                percentile(gpu, 0.95), percentile(cpu, 0.5), gpu.size(), options.frames,
                stats.frame_target_frames - start.frame_target_frames,
                stats.frame_target_partial_frames - start.frame_target_partial_frames,
                stats.frame_target_damage_copies - start.frame_target_damage_copies,
                static_cast<int>(stats.frame_target_retention),
                stats.full_repaints - start.full_repaints);
    std::printf("%-8s %-6s stage_p50_ms style=%.3f layout=%.3f paint=%.3f record=%.3f submit=%.3f "
                "stage_p95_ms style=%.3f layout=%.3f paint=%.3f record=%.3f submit=%.3f\n",
                options.mode_label.c_str(), std::string(scene).c_str(), percentile(style, 0.5),
                percentile(layout, 0.5), percentile(paint, 0.5), percentile(record, 0.5),
                percentile(submit, 0.5), percentile(style, 0.95), percentile(layout, 0.95),
                percentile(paint, 0.95), percentile(record, 0.95), percentile(submit, 0.95));
    std::fflush(stdout);
}

} // namespace

// Checks the first row through the service, as a click on its check box does, lets the window
// settle, and writes what the window painted. Needs --frame-target always: hybrid paints a full
// redraw straight into the swapchain, so its frame target is stale after one.
static std::size_t count_nodes(const tessera::ui::Node& node) {
    std::size_t total = 1;
    for (const auto& child : node.children()) {
        total += count_nodes(*child);
    }
    return total;
}

// Prints the laid-out boxes of the nodes whose class list mentions one of `needles` (a layout or
// CSS question: what size did the engine give a button, a chip, a field).
static void dump_boxes(const tessera::ui::Node& node, const std::vector<std::string_view>& needles,
                       int depth) {
    const std::string_view classes = node.class_name();
    bool match = false;
    for (const std::string_view needle : needles) {
        match = match || classes.find(needle) != std::string_view::npos;
    }
    if (match) {
        const auto& b = node.bounds();
        std::printf("%*s[%.*s] x=%.2f y=%.2f w=%.2f h=%.2f\n", depth * 2, "",
                    static_cast<int>(classes.size()), classes.data(), static_cast<double>(b.x),
                    static_cast<double>(b.y), static_cast<double>(b.width),
                    static_cast<double>(b.height));
    }
    for (const auto& child : node.children()) {
        dump_boxes(*child, needles, depth + (match ? 1 : 0));
    }
}

int run_check_shot(tessera::app::WindowHost& host, tessera::ui::Node& scene_root, AppRoot& root,
                   tessera::ui::UpdateScheduler& scheduler, const std::string& path, bool move_only,
                   bool full_repaint, int scroll_notches, int press_target) {
    // The frame pacer releases a frame per interval, so back-to-back pumps would run out before the
    // follow-up frames (a row's own update comes a frame after the list's) are due: wait real time.
    const auto settle = [&](int pumps) {
        for (int i = 0; i < pumps; ++i) {
            (void)scheduler.flush();
            (void)host.pump_once();
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    };
    settle(30);
    if (press_target) {
        // A pointer pressed (not released) on the New note button: does :active show?
        (void)host.post_input(pointer(InputEventType::PointerMove, 731.0f, 24.0f));
        settle(10);
        if (press_target == 2) {
            InputEvent down = pointer(InputEventType::PointerDown, 731.0f, 24.0f);
            down.button = tessera::ui::PointerButton::Left;
            (void)host.post_input(down);
            settle(10);
        }
    }
    if (press_target == 3) {
        // The sidebar's Delete notebook on an inner notebook raises the modal confirmation.
        root.notes().open_notebook(2);
        settle(20);
        root.notes().ask("delete_notebook");
        settle(20);
    }
    if (scroll_notches == 6000) {
        // A held-down wheel: an event every 4 ms, one pump each, always downward.
        double worst = 0.0;
        double total = 0.0;
        for (int i = 0; i < scroll_notches; ++i) {
            InputEvent wheel = pointer(InputEventType::Wheel, 450.0f, 450.0f);
            wheel.dy = (i / 1200) % 2 == 0 ? 2.0f : -2.0f; // down, then back up, and so on
            // The pointer moves too, so the row under it (and the hover state) keeps changing.
            (void)host.post_input(pointer(InputEventType::PointerMove, 450.0f,
                                          200.0f + static_cast<float>((i * 37) % 600)));
            (void)host.post_input(wheel);
            const auto t0 = std::chrono::steady_clock::now();
            (void)scheduler.flush();
            (void)host.pump_once();
            const double ms =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0)
                    .count();
            worst = std::max(worst, ms);
            total += ms;
            std::this_thread::sleep_for(std::chrono::milliseconds(4));
            if (i % 50 == 0) {
                std::fprintf(stderr, "flood %d presented=%u avg=%.1fms worst=%.1fms nodes=%zu\n", i,
                             host.stats().presented, total / 50.0, worst, count_nodes(scene_root));
                worst = 0.0;
                total = 0.0;
            }
        }
    } else if (scroll_notches > 0) {
        // Real wheel input over the list, as a user scrolling the Inbox: flicks down and back up
        // with varied sizes, a frame or two apart.
        for (int notch = 0; notch < scroll_notches; ++notch) {
            InputEvent wheel = pointer(InputEventType::Wheel, 450.0f, 450.0f);
            const float sizes[] = {1.0f, 3.0f, 30.0f, 7.0f, 120.0f};
            const float size = sizes[notch % 5];
            wheel.dy = (notch / 5) % 3 == 2 ? -size : size;
            (void)host.post_input(wheel);
            settle(1 + notch % 3);
        }
        settle(30);
    }
    const auto& ids = root.notes().visible_ids();
    if (scroll_notches > 0 || press_target != 0) {
        // Scrolled or pointed only.
    } else if (move_only) {
        root.notes().move(2);
    } else if (!ids.empty()) {
        root.notes().check_id(ids.front());
    }
    settle(30);
    if (full_repaint) {
        host.host().request_full_repaint();
        settle(5);
    }
    const auto frame = host.capture_frame_target();
    if (!frame) {
        std::fprintf(stderr, "notes: no frame target to read (use --frame-target always)\n");
        return 2;
    }
    tessera::harness::RgbaImage image;
    image.width = frame->width;
    image.height = frame->height;
    image.rgba = frame->rgba;
    const auto png = tessera::harness::encode_png(image);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!png || !out.write(png->data(), static_cast<std::streamsize>(png->size()))) {
        return 1;
    }
    std::printf("notes: wrote %s\n", path.c_str());
    return 0;
}

int run_bench_script(tessera::app::WindowHost& host, tessera::ui::Node& scene_root, AppRoot& root,
                     tessera::ui::UpdateScheduler& scheduler, const BenchScriptOptions& options) {
    // The scenes drive the window with pump_once(), which installs no live-resize callback: drag a
    // window edge while one runs and the OS resize loop would show the last frame stretched.
    struct LiveResize {
        tessera::app::WindowHost& host;
        explicit LiveResize(tessera::app::WindowHost& h) : host(h) {
            host.set_live_resize_frames(true);
        }
        ~LiveResize() { host.set_live_resize_frames(false); }
    } live_resize(host);
    if (options.scene == "geometry") {
        for (int i = 0; i < 40; ++i) {
            (void)scheduler.flush();
            (void)host.pump_once();
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        dump_boxes(scene_root,
                   {"tools", "tchip", "tbtn", "side-add", "side-input", "tinput", "list-head",
                    "topbar", "search"},
                   0);
        return 0;
    }
    if (options.scene == "check-shot" || options.scene == "move-shot" ||
        options.scene == "check-full-shot" || options.scene == "scroll-shot" ||
        options.scene == "scroll-stress" || options.scene == "scroll-flood" ||
        options.scene == "hover-shot" || options.scene == "press-shot" ||
        options.scene == "delete-shot") {
        return run_check_shot(host, scene_root, root, scheduler, options.shot_path,
                              options.scene == "move-shot", options.scene == "check-full-shot",
                              options.scene == "scroll-shot"     ? 1
                              : options.scene == "scroll-stress" ? 600
                              : options.scene == "scroll-flood"  ? 6000
                                                                 : 0,
                              options.scene == "hover-shot"    ? 1
                              : options.scene == "press-shot"  ? 2
                              : options.scene == "delete-shot" ? 3
                                                               : 0);
    }
    if (options.scene == "all") {
        for (std::size_t i = 0; i < kAllScenes; ++i) {
            run_scene(host, scene_root, root, scheduler, kSceneNames[i], options);
        }
        return 0;
    }
    for (const char* name : kSceneNames) {
        if (options.scene == name) {
            run_scene(host, scene_root, root, scheduler, name, options);
            return 0;
        }
    }
    std::fprintf(stderr, "notes: unknown --script scene '%s'\n", options.scene.c_str());
    return 2;
}

} // namespace notes
