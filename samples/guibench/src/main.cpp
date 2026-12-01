// SPDX-License-Identifier: MIT
//
// guibench: the window entry point of the gui-bench "app" scenario.
//
// Modes (run from the project root: the library sheets, the theme and the fonts load from there):
//   guibench [--rows N] [--frames N] [--live]     the window (1280x800); N > 0 frames stops after N
//   guibench --capture out.png [--rows N] [state flags]
//                                                  one windowless frame (lavapipe or any Vulkan)
// State flags, applied through the same service calls a click makes: --nav I, --segment I,
// --compare, --uncheck K (status row 0..3), --search TEXT, --sort, --live-ticks N, --menu.
// Other flags: --width W --height H --font PATH.

#include "App.hpp"
#include "dashboard_service.hpp"

#include "tessera/app/window.hpp"
#include "tessera/appfw/service_context.hpp"
#include "tessera/harness/image_compare.hpp"
#include "tessera/runtime/steady_clock.hpp"
#include "tessera/runtime/timer_queue.hpp"
#include "tessera/ui/scene/behavior_forward.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"
#include "tessera/ui/style/compiled_stylesheet.hpp"
#include "tessera/ui/style/theme_asset.hpp"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace {

constexpr tessera::ui::NodeId kRootId = 900;
constexpr double kLiveIntervalSeconds = 0.1; // the reference's LIVE_INTERVAL_MS

constexpr const char* kFontRegular = "assets/fonts/IBMPlexSans-Regular.ttf";
constexpr const char* kFontSemiBold = "assets/fonts/IBMPlexSans-SemiBold.ttf";
constexpr const char* kFontBold = "assets/fonts/IBMPlexSans-Bold.ttf";
constexpr const char* kLibrarySheets[] = {"button.css", "switch.css", "checkbox.css", "layout.css"};

std::string read_text(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return {};
    }
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

std::string load_css() {
    std::string css;
    for (const char* sheet : kLibrarySheets) {
        css += read_text(std::string("packages/tessera-ui/") + sheet) + "\n";
    }
    const std::string app = read_text("ui/app.css");
    return app.empty() ? std::string() : css + app;
}

bool configure_theme(tessera::app::AppHost& host) {
    const auto asset = tessera::ui::style::parse_theme_asset(
        read_text("packages/tessera-ui/themes/instrument.theme.json"));
    if (!asset) {
        std::cerr << "guibench: theme asset: " << asset.error().message << "\n";
        return false;
    }
    host.register_embedded_theme(tessera::ui::style::serialize_theme_asset(*asset));
    return host.set_theme("instrument-light");
}

} // namespace

int main(int argc, char** argv) {
    std::string capture;
    std::string font = kFontRegular;
    int frames = 0;
    int rows = 30;
    int width = 1280;
    int height = 800;
    int nav = 0;
    int segment = 0;
    int live_ticks = 0;
    int uncheck_mask = 0;
    bool compare = false;
    bool sort = false;
    bool menu = false;
    bool live = false;
    std::string search;
    for (int index = 1; index < argc; ++index) {
        const std::string arg(argv[index]);
        const bool value = index + 1 < argc;
        if (arg == "--capture" && value) {
            capture = argv[++index];
        } else if (arg == "--frames" && value) {
            frames = std::atoi(argv[++index]);
        } else if (arg == "--rows" && value) {
            rows = std::atoi(argv[++index]);
        } else if (arg == "--font" && value) {
            font = argv[++index];
        } else if (arg == "--width" && value) {
            width = std::atoi(argv[++index]);
        } else if (arg == "--height" && value) {
            height = std::atoi(argv[++index]);
        } else if (arg == "--nav" && value) {
            nav = std::atoi(argv[++index]);
        } else if (arg == "--segment" && value) {
            segment = std::atoi(argv[++index]);
        } else if (arg == "--uncheck" && value) {
            uncheck_mask |= 1 << std::atoi(argv[++index]);
        } else if (arg == "--search" && value) {
            search = argv[++index];
        } else if (arg == "--live-ticks" && value) {
            live_ticks = std::atoi(argv[++index]);
        } else if (arg == "--compare") {
            compare = true;
        } else if (arg == "--sort") {
            sort = true;
        } else if (arg == "--menu") {
            menu = true;
        } else if (arg == "--live") {
            live = true;
        } else {
            std::cerr << "usage: guibench [--rows N] [--frames N] [--live] [--capture out.png] "
                         "[--nav I] [--segment I] [--compare] [--uncheck K] [--search TEXT] "
                         "[--sort] [--live-ticks N] [--menu] [--width W] [--height H] "
                         "[--font PATH]\n";
            return arg == "--help" ? 0 : 2;
        }
    }
    if (rows < 0) {
        rows = 0;
    }
    if (read_text(font).empty()) {
        std::cerr << "guibench: cannot read the font '" << font << "'; run from the project root\n";
        return 1;
    }
    const std::string css = load_css();
    if (css.empty()) {
        std::cerr << "guibench: cannot read ui/app.css; run from the project root\n";
        return 1;
    }

    tessera::ui::Node root{kRootId};
    tessera::ui::UpdateScheduler scheduler;
    guibench::DashboardService service(scheduler, static_cast<std::size_t>(rows));
    tessera::appfw::ServiceContext services;
    if (!services.provide<guibench::DashboardService>(service).has_value() ||
        !services.freeze().has_value()) {
        std::cerr << "guibench: the service registry rejected the service\n";
        return 1;
    }

    guibench::App app;
    app.build(root);
    app.attach_scheduler(scheduler);
    app.mount(services);
    app.update(); // a service-reading component renders for real only after mount

    tessera::app::WindowOptions options;
    options.title = "Acme Analytics";
    options.width = static_cast<std::uint32_t>(width);
    options.height = static_cast<std::uint32_t>(height);
    options.font_path = font;
    options.extra_font_paths = {kFontSemiBold, kFontBold};

    const auto sheet_for_window = [&] {
        tessera::ui::style::MediaContext media;
        media.viewport_width = static_cast<double>(options.width);
        media.viewport_height = static_cast<double>(options.height);
        return tessera::ui::style::compile_stylesheet(css, tessera::ui::style::Origin::Author, {},
                                                      media);
    };

    // The state both modes start in, set through the calls a click or a keystroke makes.
    const auto start_state = [&] {
        service.select_nav(nav);
        service.set_segment(segment);
        if (compare) {
            service.toggle_compare();
        }
        for (int k = 0; k < 4; ++k) {
            if ((uncheck_mask >> k) & 1) {
                service.toggle_status(k);
            }
        }
        if (!search.empty()) {
            service.search(search);
        }
        if (sort) {
            service.sort_amount();
        }
        if (menu) {
            service.toggle_menu();
        }
        if (live || live_ticks > 0) {
            service.toggle_live();
        }
        for (int i = 0; i < live_ticks; ++i) {
            service.tick();
        }
        (void)scheduler.flush();
    };

    if (!capture.empty()) {
        start_state();
        tessera::app::CaptureOptions shot;
        shot.width = options.width;
        shot.height = options.height;
        shot.font_path = font;
        shot.extra_font_paths = options.extra_font_paths;
        shot.scheduler = &scheduler;
        shot.configure_host = [](tessera::app::AppHost& host) { configure_theme(host); };
        const auto frame = tessera::app::capture_frame(root, sheet_for_window(), shot);
        if (!frame) {
            std::cout << "guibench: skipped (Vulkan device unavailable)\n";
            return 0;
        }
        tessera::harness::RgbaImage image;
        image.width = frame->width;
        image.height = frame->height;
        image.rgba = frame->rgba;
        const auto png = tessera::harness::encode_png(image);
        std::ofstream out(capture, std::ios::binary | std::ios::trunc);
        if (!png || !out.write(png->data(), static_cast<std::streamsize>(png->size()))) {
            std::cerr << "guibench: cannot write " << capture << "\n";
            return 1;
        }
        std::cout << "guibench: captured " << capture << " (" << frame->width << "x"
                  << frame->height << ")\n";
        return 0;
    }

    tessera::app::WindowDeviceOptions device_options;
    device_options.font_path = font;
    device_options.extra_font_paths = options.extra_font_paths;
    tessera::app::WindowDevice group(device_options);
    if (!group.available()) {
        std::cout << "guibench: skipped (Vulkan device unavailable)\n";
        return 0;
    }
    tessera::app::WindowHost host(root, sheet_for_window(), options, group, &scheduler);
    if (!host.available()) {
        std::cout << "guibench: skipped (no window backend or presentation surface)\n";
        return 0;
    }
    if (!configure_theme(host.host())) {
        return 1;
    }

    // The live timer: a periodic timer of the loop's timer queue ticks the service every 100 ms
    // while the switch is on, and the loop parks until the next deadline when nothing else moves.
    tessera::runtime::TimerQueue timers;
    tessera::runtime::SteadyClock clock;
    std::optional<tessera::runtime::TimerId> live_timer;
    group.loop().set_timer_queue(&timers);
    service.set_on_live([&](bool on) {
        if (live_timer) {
            timers.cancel(*live_timer);
            live_timer.reset();
        }
        if (on) {
            live_timer = timers.schedule_periodic(
                clock.now_seconds() + kLiveIntervalSeconds, kLiveIntervalSeconds, [&] {
                    service.tick();
                    group.loop().request_frame();
                });
        }
    });
    start_state();

    // What bind_behaviors does: attach the behaviors of the tree (the Buttons' press feedback) and
    // refresh them on each input batch.
    struct Binding {
        guibench::App* app;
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
    const tessera::app::WindowFrameStats stats = host.run(static_cast<std::uint32_t>(frames));
    std::cout << "guibench: frames=" << stats.frames << " presented=" << stats.presented << "\n";
    host.set_input_hook(nullptr);
    tessera::ui::detach_behaviors_of(app);
    group.loop().set_timer_queue(nullptr);
    return 0;
}
