// SPDX-License-Identifier: MIT
//
// Notes: the window entry point and the composition root. It builds the generated component,
// compiles the stylesheet, runs the app window, and adds the services (app_root.hpp), Storage and
// the completion queue that delivers storage results back to the UI thread.
//
// Modes:
//   notes [--frames N] [--seed [N]] [--trace OUT.json]
//                                      the window; N > 0 frames stops after N frames; --seed fills
//                                      the library with N demo notes (14 by default) and keeps them
//                                      off disk
//   notes --capture out.png [--route PATH | --open ID] [--theme dark] [--lang vi] [--scale s|m|l]
//         [--frame-target off|hybrid|always] [--seed [N]] [--query TEXT] [--tag NAME] [--check K]
//         [--width W --height H]
//                                      one windowless frame of a screen (the golden lane)
//   notes --record DIR [--fps N] [--seed [N]] [--width W --height H]
//                                      the scripted demo session as DIR/frame_NNNN.png
//   Run from the project root: the library sheets, the theme asset and locales/ are read from
//   there.

#include "App.hpp"
#include "app_files.hpp"
#include "app_root.hpp"
#include "bench_script.hpp"
#include "persistence.hpp"
#include "platform_support.hpp"
#include "record_script.hpp"
#include "seed.hpp"

#include "tessera/app/caret_seam.hpp"
#include "tessera/app/window.hpp"
#include "tessera/appfw/shell.hpp"
#include "tessera/appfw/storage.hpp"
#include "tessera/diagnostics/memory.hpp"
#include "tessera/diagnostics/trace.hpp"
#include "tessera/hal/filesystem.hpp"
#include "tessera/harness/image_compare.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/worker_io_executor.hpp"
#include "tessera/ui/scene/behavior_forward.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"
#include "tessera/ui/style/theme/theme_asset.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <span>
#include <string>
#include <vector>

namespace {

constexpr tessera::ui::NodeId kRootId = 900;

} // namespace

int main(int argc, char** argv) {
    std::string capture;
    std::string font = notes::resolve_font();
    std::string route = "/notebook/0";
    std::string theme = "instrument-light";
    std::string lang = "en";
    std::string scale = "m";
    std::string data_dir = "notes-data";
    std::string frame_target = "off";
    int draw_cache_mb = -1; // -1 keeps the runtime default (drawListCacheBudgetMb)
    std::string script;
    bool show = false;
    int script_frames = 120;
    std::string query;
    std::string tag;
    int frames = 0;
    int seed = 0;
    int check = 0;
    int check_row = -1;
    std::string shot_path = "check-shot.png";
    int width = 900;
    int height = 620;
    int open_id = -1;
    std::string record_dir;
    int fps = 30;
    std::string trace_file;
    bool memory = false;
    for (int index = 1; index < argc; ++index) {
        const std::string arg(argv[index]);
        const bool value = index + 1 < argc;
        if (arg == "--capture" && value) {
            capture = argv[++index];
        } else if (arg == "--frames" && value) {
            frames = std::atoi(argv[++index]);
        } else if (arg == "--font" && value) {
            font = argv[++index];
        } else if (arg == "--route" && value) {
            route = argv[++index];
        } else if (arg == "--theme" && value) {
            theme = std::string("instrument-") + argv[++index];
        } else if (arg == "--lang" && value) {
            lang = argv[++index];
        } else if (arg == "--scale" && value) {
            scale = argv[++index];
        } else if (arg == "--data-dir" && value) {
            data_dir = argv[++index];
        } else if (arg == "--open" && value) {
            open_id = std::atoi(argv[++index]);
        } else if (arg == "--query" && value) {
            query = argv[++index];
        } else if (arg == "--tag" && value) {
            tag = argv[++index];
        } else if (arg == "--check" && value) {
            check = std::atoi(argv[++index]);
        } else if (arg == "--width" && value) {
            width = std::atoi(argv[++index]);
        } else if (arg == "--height" && value) {
            height = std::atoi(argv[++index]);
        } else if (arg == "--record" && value) {
            record_dir = argv[++index];
        } else if (arg == "--fps" && value) {
            fps = std::max(1, std::atoi(argv[++index]));
        } else if (arg == "--script" && value) {
            script = argv[++index];
        } else if (arg == "--memory") {
            memory = true;
        } else if (arg == "--show") {
            show = true;
        } else if (arg == "--script-frames" && value) {
            script_frames = std::atoi(argv[++index]);
        } else if (arg == "--shot" && value) {
            shot_path = argv[++index];
        } else if (arg == "--check-row" && value) {
            check_row = std::atoi(argv[++index]);
        } else if (arg == "--draw-cache-mb" && value) {
            draw_cache_mb = std::atoi(argv[++index]);
        } else if (arg == "--frame-target" && value) {
            frame_target = argv[++index];
        } else if (arg == "--trace" && value) {
            trace_file = argv[++index];
        } else if (arg == "--seed") {
            // An optional count: `--seed` alone is a small realistic library, `--seed 5000` a big
            // one.
            seed = index + 1 < argc && argv[index + 1][0] >= '0' && argv[index + 1][0] <= '9'
                       ? std::atoi(argv[++index])
                       : 14;
        } else {
            std::cerr << "usage: notes [--capture out.png] [--route PATH] [--theme light|dark] "
                         "[--lang en|vi] [--scale s|m|l] [--seed [N]] [--open ID] [--query TEXT] "
                         "[--tag NAME] [--check K] [--width W] [--height H] [--frames N] "
                         "[--data-dir DIR] [--font PATH] [--frame-target off|hybrid|always] "
                         "[--script SCENE] [--script-frames N] [--show] [--check-row K] "
                         "[--trace OUT.json] [--memory]\n";
            return arg == "--help" ? 0 : 2;
        }
    }
    if (notes::read_text(font).empty()) {
        std::cerr << "notes: cannot read the font '" << font << "'; pass --font\n";
        return 1;
    }
    const std::string css = notes::load_css();
    if (css.empty()) {
        std::cerr << "notes: cannot read ui/app.css; run from the project root\n";
        return 1;
    }

    tessera::ui::Node root{kRootId};
    tessera::ui::UpdateScheduler scheduler;
    notes::AppRootConfig config;
    config.now = notes::now_label;
    auto composed = notes::AppRoot::create(scheduler, config);
    if (!composed) {
        std::cerr << "notes: " << composed.error() << "\n";
        return 1;
    }
    notes::AppRoot& app_root = **composed;

    notes::App app;
    app.build(root);
    app.attach_scheduler(scheduler);
    // Components with an `<Overlay>` (AlertDialog) resolve `OverlayService` at mount, and the host
    // exists only once the window or capture rig is built; each path mounts the app right after.
    const auto mount_app = [&](tessera::app::AppHost& host) {
        app_root.attach_overlays(host.overlays());
        app.mount(app_root.services());
        app.update(); // a service-reading component renders for real only after mount
    };

    // The generated fields expose no text runtimes, so the seam answers the driver's caret policy
    // and target by walking the scene from the root (issue #1273). It walks the tree the app builds
    // into `root`, which is stable for the host's lifetime.
    tessera::app::CaretSeam caret_seam(root);

    tessera::app::WindowOptions options;
    options.title = "Notes";
    notes::TraceClock trace_clock;
    tessera::diagnostics::TraceRecorder trace(16384);
    const bool trace_enabled = !trace_file.empty();
    if (trace_enabled) {
        trace.set_clock(&trace_clock);
        trace.start();
        options.trace = &trace;
    }
    const auto write_trace = [&]() {
        if (!trace_enabled) {
            return true;
        }
        trace.stop();
        const std::string document = tessera::diagnostics::to_perfetto_trace_json(trace);
        std::ofstream out(trace_file, std::ios::binary | std::ios::trunc);
        if (!out.write(document.data(), static_cast<std::streamsize>(document.size()))) {
            std::cerr << "notes: cannot write trace " << trace_file << "\n";
            return false;
        }
        std::cout << "notes: trace " << trace_file << " (" << trace.size() << " events, "
                  << trace.dropped() << " dropped)\n";
        return true;
    };
    caret_seam.install(options);
    options.width = static_cast<std::uint32_t>(width);
    options.height = static_cast<std::uint32_t>(height);
    options.font_path = font;
    // A script redraws as fast as it can, which flickers; it runs in a hidden window unless --show.
    options.visible = script.empty() || show;
    options.blocking_font_load = !script.empty(); // the script pumps frame by frame
    if (draw_cache_mb >= 0) {
        options.runtime.draw_list_cache_budget_mb = static_cast<std::uint32_t>(draw_cache_mb);
    }
    if (frame_target == "off") {
        // The runtime default is Hybrid (ADR-083), so `off` must be selected explicitly or the
        // bench's mode label would misreport the frame target it measured (#1855).
        options.runtime.frame_target = tessera::FrameTargetMode::Off;
    } else if (frame_target == "hybrid") {
        options.runtime.frame_target = tessera::FrameTargetMode::Hybrid;
    } else if (frame_target == "always") {
        options.runtime.frame_target = tessera::FrameTargetMode::Always;
    } else {
        std::cerr << "notes: --frame-target takes off, hybrid or always\n";
        return 2;
    }

    // The state both modes start in: the (seeded) library, the language and theme, the route and
    // whatever filter the flags ask for. Without the initial route the Outlet is empty and the
    // window presents a blank frame.
    const auto start_scene = [&] {
        if (seed > 0) {
            app_root.notes().load(notes::seed_library(seed));
        }
        app_root.ui().setScale(scale);
        app_root.router().push(route);
        (void)scheduler.flush();
        if (!tag.empty()) {
            const auto& tags = app_root.notes().tags().get();
            for (std::size_t i = 0; i < tags.size(); ++i) {
                if (tags[i].name == tag) {
                    app_root.notes().toggle_tag(static_cast<int>(i));
                }
            }
        }
        if (!query.empty()) {
            app_root.notes().search(query);
        }
        for (int i = 0; i < check; ++i) {
            app_root.notes().toggle_check();
            app_root.notes().move(1);
        }
        if (open_id >= 0) {
            app_root.notes().open(open_id); // loads the draft and navigates to the note
        }
        (void)scheduler.flush();
    };

    // The media-independent prepared sheet (issue #1251): the window and capture paths resolve it
    // against their own rectangle and re-resolve it when a resize crosses the narrow-window
    // breakpoint, so `@media (max-width: ...)` follows the window instead of a size frozen at
    // startup (the workaround this replaced: a hand-compiled sheet per size).
    const tessera::ui::style::PreparedStyleSheet sheet =
        tessera::ui::style::prepare_stylesheet(css);

    if (!record_dir.empty()) {
        // A scripted session as frames (see record_script.hpp); the session sets its own language
        // and theme, so it starts in the defaults.
        tessera::app::CaptureOptions shot;
        shot.width = options.width;
        shot.height = options.height;
        shot.font_path = font;
        shot.scheduler = &scheduler;
        notes::RecordOptions record;
        record.directory = record_dir;
        record.fps = static_cast<std::uint32_t>(fps);
        // The capture rig owns the host, so mount inside its configure hook and unmount before it
        // tears the host down (the overlay bindings close their entries on it).
        shot.before_teardown = [&app](tessera::app::AppHost&) { app.unmount(); };
        return notes::run_record(root, sheet, shot, app_root, scheduler, record, start_scene,
                                 [&](tessera::app::AppHost& host, const std::string& name) {
                                     (void)notes::configure_theme(host, name);
                                     mount_app(host);
                                 });
    }

    if (!capture.empty()) {
        // The golden lane: a deterministic scene, no storage and no window.
        app_root.locale().change_language(lang);
        app_root.ui().setDark(theme == "instrument-dark");
        app_root.ui().setLang(lang);
        start_scene();
        tessera::app::CaptureOptions shot;
        shot.width = options.width;
        shot.height = options.height;
        shot.font_path = font;
        shot.scheduler = &scheduler;
        shot.configure_host = [&](tessera::app::AppHost& host) {
            notes::configure_theme(host, theme);
            mount_app(host);
        };
        shot.before_teardown = [&app](tessera::app::AppHost&) { app.unmount(); };
        // --check-row K: check row K after the first frame, as a click on its check box does, so
        // the capture shows the re-render that follows a change (the static --check does not).
        const auto frame = tessera::app::capture_frame(root, sheet, shot, [&] {
            const auto& ids = app_root.notes().visible_ids();
            if (check_row >= 0 && static_cast<std::size_t>(check_row) < ids.size()) {
                app_root.notes().check_id(ids[static_cast<std::size_t>(check_row)]);
                (void)scheduler.flush();
            }
        });
        if (!frame) {
            std::cout << "notes: skipped (Vulkan device unavailable)\n";
            return 0;
        }
        tessera::harness::RgbaImage image;
        image.width = frame->width;
        image.height = frame->height;
        image.rgba = frame->rgba;
        const auto png = tessera::harness::encode_png(image);
        std::ofstream out(capture, std::ios::binary | std::ios::trunc);
        if (!png || !out.write(png->data(), static_cast<std::streamsize>(png->size()))) {
            std::cerr << "notes: cannot write " << capture << "\n";
            return 1;
        }
        std::cout << "notes: captured " << capture << " (" << frame->width << "x" << frame->height
                  << ")\n";
        return 0;
    }

    // Persistence: Storage runs its file work on a worker; the completion queue hands each result
    // back to the UI thread, where the window loop drains it every tick.
    tessera::runtime::CompletionQueue completions;
    tessera::runtime::WorkerIoExecutor executor(completions);
    const auto files = tessera::hal::create_native_file_system();
    (void)files->create_directory(data_dir);
    tessera::appfw::StorageConfig storage_config;
    storage_config.root = data_dir;
    tessera::appfw::Storage storage(storage_config, executor, *files);
    // The group owns the physical device, the process platform and the font, so it takes the font
    // path (a group built without one crashes the first window that draws text). Built before the
    // shell so the Win32 shell back end can borrow the platform's clipboard (ADR-142 landing 5).
    tessera::app::WindowDeviceOptions device_options;
    device_options.font_path = font;
    tessera::app::WindowDevice group(device_options);
    std::unique_ptr<tessera::appfw::ShellBackend> shell_backend;
    if (tessera::hal::Platform* const platform = group.platform(); platform != nullptr) {
        shell_backend = notes::create_shell_backend(*platform, executor, completions);
    }
    if (shell_backend == nullptr) {
        std::cout << "notes: skipped (no platform available)\n";
        return 0;
    }
    tessera::appfw::ShellService shell(tessera::appfw::ShellConfig{}, *shell_backend, completions);
    notes::Persistence persistence(storage, shell, app_root.notes(), app_root.ui());
    if (!group.available()) {
        std::cout << "notes: skipped (Vulkan device unavailable)\n";
        return 0;
    }
    group.loop().set_completion_queue(&completions);
    group.set_completion_wake(&completions);
    tessera::app::WindowHost host(root, sheet, options, group, &scheduler);
    if (!host.available()) {
        std::cout << "notes: skipped (no window backend or presentation surface)\n";
        return 0;
    }
    if (!notes::configure_theme(host.host(), "instrument-light")) {
        return 1;
    }
    mount_app(host.host());
    // The store's dark flag is the theme: the toggles set it, the host applies it (a handler cannot
    // call useThemeState's setter yet).
    struct ThemeSync {
        tessera::app::WindowHost* host;
        static void on_state(void* user, const notes::gen::NotesUi& state) {
            auto& self = *static_cast<ThemeSync*>(user);
            (void)self.host->host().set_theme(state.dark ? "instrument-dark" : "instrument-light");
        }
    } theme_sync{&host};
    const auto theme_subscription =
        app_root.ui().state().subscribe(&ThemeSync::on_state, &theme_sync);
    start_scene();
    if (seed > 0) {
        // Demo data is not the user's: keep it off the disk (the prefs still load and save).
        app_root.notes().set_on_change({});
    } else {
        struct Applied {
            tessera::app::WindowHost* host;
            notes::AppRoot* root;
        } applied{&host, &app_root};
        // Saved prefs choose the theme and the language once they arrive.
        persistence.load(
            [](void* user, const notes::gen::NotesUi& prefs) {
                auto& state = *static_cast<Applied*>(user);
                state.host->host().set_theme(prefs.dark ? "instrument-dark" : "instrument-light");
                state.root->locale().change_language(prefs.lang);
            },
            &applied);
    }
    // What bind_behaviors does: attach the hotkeys of the tree and run their handlers on each input
    // batch. The host realizes the VirtualList rows itself after layout.
    struct Binding {
        notes::App* app;
        static void on_input(void* user, tessera::ui::InputRouter&,
                             std::span<const tessera::ui::BindingId> fired) {
            auto& self = *static_cast<Binding*>(user);
            for (const tessera::ui::BindingId id : fired) {
                (void)tessera::ui::dispatch_behavior_accelerator_of(*self.app, id);
            }
            tessera::ui::refresh_behaviors_of(*self.app);
        }
    } binding{&app};
    tessera::ui::attach_behaviors_of(app, host.input_router());
    host.set_input_hook(&Binding::on_input, &binding);
    if (!script.empty()) {
        notes::BenchScriptOptions bench;
        bench.scene = script;
        bench.frames = static_cast<std::uint32_t>(std::max(1, script_frames));
        bench.mode_label = frame_target;
        bench.shot_path = shot_path;
        const int code = notes::run_bench_script(host, root, app_root, scheduler, bench);
        host.set_input_hook(nullptr);
        tessera::ui::detach_behaviors_of(app);
        app.unmount();
        executor.shutdown();
        (void)write_trace();
        return code;
    }
    const tessera::app::WindowFrameStats stats = host.run(static_cast<std::uint32_t>(frames));
    std::cout << "notes: frames=" << stats.frames << " presented=" << stats.presented << "\n";
    std::cout << "notes: frame_target=" << frame_target << " frames=" << stats.frame_target_frames
              << " partial=" << stats.frame_target_partial_frames
              << " damage_copies=" << stats.frame_target_damage_copies
              << " fallbacks=" << stats.frame_target_fallbacks
              << " retention=" << static_cast<int>(stats.frame_target_retention)
              << " gpu_ms=" << stats.last_gpu_frame_time_ms << "\n";
    if (memory) {
        std::cout << tessera::diagnostics::format_memory_report(stats.process_memory,
                                                                stats.gpu_memory);
    }
    host.set_input_hook(nullptr);
    tessera::ui::detach_behaviors_of(app);
    app.unmount();
    executor.shutdown();
    (void)write_trace();
    return 0;
}
