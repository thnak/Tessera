// SPDX-License-Identifier: MIT
//
// Notes: the window entry point and the composition root. It is the shape `tessera new` writes
// (build the generated component, compile the stylesheet, run the app window) plus the three things
// a complete app adds: the services (app_root.hpp), the Storage that persists the notes and the
// store (persistence.hpp), and the completion queue that delivers the storage results back to the
// UI thread.
//
// Modes:
//   notes [--frames N] [--seed]        the window; N > 0 stops after N frames
//   notes --capture out.png [--route PATH | --open ID] [--theme dark] [--lang vi] [--seed]
//                                      one windowless frame of a screen (the golden lane)
//   Run from the project root: the library sheets, the theme asset and locales/ are read from
//   there.

#include "App.hpp"
#include "app_root.hpp"
#include "persistence.hpp"

#include "tessera/app/window.hpp"
#include "tessera/appfw/storage.hpp"
#include "tessera/hal/filesystem.hpp"
#include "tessera/harness/image_compare.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/worker_io_executor.hpp"
#include "tessera/ui/scene/behavior_forward.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"
#include "tessera/ui/style/compiled_stylesheet.hpp"
#include "tessera/ui/style/theme_asset.hpp"

#include <chrono>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <iostream>
#include <iterator>
#include <span>
#include <string>
#include <vector>

namespace {

constexpr tessera::ui::NodeId kRootId = 900;

constexpr const char* kFontCandidates[] = {
    "assets/fonts/Inter-Regular.ttf",
    "assets/fonts/NotoSans-Regular.ttf",
};
constexpr const char* kLibrarySheets[] = {"button.css", "switch.css", "radio.css",    "divider.css",
                                          "layout.css", "card.css",   "textfield.css"};

std::string read_text(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return {};
    }
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

std::string resolve_font() {
    for (const char* candidate : kFontCandidates) {
        if (!read_text(candidate).empty()) {
            return candidate;
        }
    }
    return kFontCandidates[0];
}

std::string load_css() {
    std::string css;
    for (const char* sheet : kLibrarySheets) {
        css += read_text(std::string("packages/tessera-ui/") + sheet) + "\n";
    }
    const std::string app = read_text("ui/app.css");
    return app.empty() ? std::string() : css + app;
}

bool configure_theme(tessera::app::AppHost& host, const std::string& theme) {
    const auto asset = tessera::ui::style::parse_theme_asset(
        read_text("packages/tessera-ui/themes/instrument.theme.json"));
    if (!asset) {
        std::cerr << "notes: theme asset: " << asset.error().message << "\n";
        return false;
    }
    host.register_embedded_theme(tessera::ui::style::serialize_theme_asset(*asset));
    return host.set_theme(theme);
}

// "2026-11-29 17:05", local time: the label a saved note shows.
std::string now_label() {
    const std::time_t t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char text[32];
    std::strftime(text, sizeof text, "%Y-%m-%d %H:%M", &tm);
    return text;
}

// The notes the capture lane shows; the app itself starts empty on a first launch.
std::vector<notes::Note> seed_notes() {
    return {
        {3, "Groceries", "Oranges, rice, green tea", "2026-11-29 09:12", ""},
        {2, "Release checklist", "Tag the build, update the changelog, announce",
         "2026-11-28 17:40", ""},
        {1, "Ideas", "A notes app that opens instantly", "2026-11-27 21:05", ""},
    };
}

} // namespace

int main(int argc, char** argv) {
    std::string capture;
    std::string font = resolve_font();
    std::string route = "/";
    std::string theme = "instrument-light";
    std::string lang = "en";
    std::string data_dir = "notes-data";
    int frames = 0;
    bool seed = false;
    int open_id = -1;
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
        } else if (arg == "--data-dir" && value) {
            data_dir = argv[++index];
        } else if (arg == "--open" && value) {
            open_id = std::atoi(argv[++index]);
        } else if (arg == "--seed") {
            seed = true;
        } else {
            std::cerr << "usage: notes [--capture out.png] [--route PATH] [--theme light|dark] "
                         "[--lang en|vi] [--seed] [--open ID] [--frames N] [--data-dir DIR] "
                         "[--font PATH]\n";
            return arg == "--help" ? 0 : 2;
        }
    }
    if (read_text(font).empty()) {
        std::cerr << "notes: cannot read the font '" << font << "'; pass --font\n";
        return 1;
    }
    const std::string css = load_css();
    if (css.empty()) {
        std::cerr << "notes: cannot read ui/app.css; run from the project root\n";
        return 1;
    }

    tessera::ui::Node root{kRootId};
    tessera::ui::UpdateScheduler scheduler;
    notes::AppRootConfig config;
    config.now = now_label;
    auto composed = notes::AppRoot::create(scheduler, config);
    if (!composed) {
        std::cerr << "notes: " << composed.error() << "\n";
        return 1;
    }
    notes::AppRoot& app_root = **composed;

    notes::App app;
    app.build(root);
    app.attach_scheduler(scheduler);
    app.mount(app_root.services());
    app.update(); // a service-reading component renders for real only after mount

    tessera::app::WindowOptions options;
    options.title = "Notes";
    options.width = 900;
    options.height = 620;
    options.font_path = font;

    if (!capture.empty()) {
        // The golden lane: a deterministic scene (seeded notes, a fixed route, theme and language),
        // no storage and no window.
        if (seed) {
            app_root.notes().load(seed_notes());
        }
        app_root.locale().change_language(lang);
        app_root.ui().setDark(theme == "instrument-dark");
        app_root.ui().setLang(lang);
        if (open_id >= 0) {
            app_root.notes().open(open_id); // loads the draft and navigates to /note/<id>
        } else {
            app_root.router().push(route);
        }
        (void)scheduler.flush();
        app.child_3().sync_rows(root);
        tessera::app::CaptureOptions shot;
        shot.width = options.width;
        shot.height = options.height;
        shot.font_path = font;
        shot.scheduler = &scheduler;
        shot.configure_host = [&theme](tessera::app::AppHost& host) {
            configure_theme(host, theme);
        };
        const auto frame =
            tessera::app::capture_frame(root, tessera::ui::style::compile_stylesheet(css), shot);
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

    // The window needs the same starting scene the capture lane builds: without the initial route
    // the Outlet is empty and the window presents a white frame. --seed fills the list too.
    if (seed) {
        app_root.notes().load(seed_notes());
    }
    app_root.router().push(route);
    (void)scheduler.flush();
    app.child_3().sync_rows(root);

    // Persistence: Storage runs its file work on a worker; the completion queue hands each result
    // back to the UI thread, where the window loop drains it every tick.
    tessera::runtime::CompletionQueue completions;
    tessera::runtime::WorkerIoExecutor executor(completions);
    const auto files = tessera::hal::create_native_file_system();
    (void)files->create_directory(data_dir);
    tessera::appfw::StorageConfig storage_config;
    storage_config.root = data_dir;
    tessera::appfw::Storage storage(storage_config, executor, *files);
    notes::Persistence persistence(storage, app_root.notes(), app_root.ui());
    // The group owns the device and the font, so it takes the font path (a group built without one
    // crashes the first window that draws text).
    tessera::app::WindowDeviceOptions device_options;
    device_options.font_path = font;
    tessera::app::WindowDevice group(device_options);
    if (!group.available()) {
        std::cout << "notes: skipped (Vulkan device unavailable)\n";
        return 0;
    }
    group.loop().set_completion_queue(&completions);
    group.set_completion_wake(&completions);
    tessera::app::WindowHost host(root, tessera::ui::style::compile_stylesheet(css), options, group,
                                  &scheduler);
    if (!host.available()) {
        std::cout << "notes: skipped (no window backend or presentation surface)\n";
        return 0;
    }
    if (!configure_theme(host.host(), "instrument-light")) {
        return 1;
    }
    // Saved prefs choose the theme and the language once they arrive.
    struct Applied {
        tessera::app::WindowHost* host;
        notes::AppRoot* root;
    } applied{&host, &app_root};
    persistence.load(
        [](void* user, const notes::gen::NotesUi& prefs) {
            auto& state = *static_cast<Applied*>(user);
            state.host->host().set_theme(prefs.dark ? "instrument-dark" : "instrument-light");
            state.root->locale().change_language(prefs.lang);
        },
        &applied);
    // What bind_behaviors does (attach the hotkeys of the tree, run their handlers on each input
    // batch) plus the one thing a VirtualList needs from the host: after every batch and whenever
    // the rows change, realize the rows that fit the viewport.
    struct Binding {
        notes::App* app;
        tessera::ui::Node* root;
        tessera::app::WindowHost* host;
        static void on_input(void* user, tessera::ui::InputRouter&,
                             std::span<const tessera::ui::BindingId> fired) {
            auto& self = *static_cast<Binding*>(user);
            for (const tessera::ui::BindingId id : fired) {
                (void)tessera::ui::dispatch_behavior_accelerator_of(*self.app, id);
            }
            tessera::ui::refresh_behaviors_of(*self.app);
            self.app->child_3().sync_rows(*self.root);
        }
        static void on_rows(void* user, const std::vector<notes::Note>&) {
            auto& self = *static_cast<Binding*>(user);
            self.app->child_3().sync_rows(*self.root);
        }
    } binding{&app, &root, &host};
    tessera::ui::attach_behaviors_of(app, host.input_router());
    host.set_input_hook(&Binding::on_input, &binding);
    const auto rows = app_root.notes().items().subscribe(&Binding::on_rows, &binding);
    const tessera::app::WindowFrameStats stats = host.run(static_cast<std::uint32_t>(frames));
    std::cout << "notes: frames=" << stats.frames << " presented=" << stats.presented << "\n";
    host.set_input_hook(nullptr);
    tessera::ui::detach_behaviors_of(app);
    executor.shutdown();
    return 0;
}
