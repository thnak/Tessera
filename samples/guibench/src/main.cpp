// SPDX-License-Identifier: MIT
//
// guibench: the window entry point of the gui-bench "app" scenario.
//
// Modes (run from the project root: the library sheets, the theme and the fonts load from there):
//   guibench [--rows N] [--frames N] [--live] [--no-vsync]
//                       the window (1280x800); N > 0 frames stops after N
//   guibench --capture out.png [--rows N] [state flags]
//                       one windowless frame (lavapipe or any Vulkan)
// State flags, applied through the same service calls a click makes: --nav I, --segment I,
// --compare, --uncheck K (status row 0..3), --search TEXT, --sort, --live-ticks N, --menu.
// Scripted input for checking the wiring (window mode, run before the frames): --click X,Y and
// --hover X,Y (repeatable, in order) and --type TEXT (into the focused field), plus --shot FILE to
// read the live window back (a synthetic --hover does not turn :hover on in this harness, see
// IDIOMS.md); the state of the service is printed after them. Other flags: --width W --height H
// --font PATH.

#include "App.hpp"
#include "bench.hpp"
#include "dashboard_service.hpp"
#include "guibench_vector_assets.hpp"

#include "tessera/app/window.hpp"
#include "tessera/appfw/service_context.hpp"
#include "tessera/harness/image_compare.hpp"
#include "tessera/runtime/steady_clock.hpp"
#include "tessera/runtime/timer_queue.hpp"
#include "tessera/ui/input.hpp"
#include "tessera/ui/scene/behavior_forward.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"
#include "tessera/ui/style/theme/theme_asset.hpp"

#include <array>
#include <cstdlib>
#include <cstring>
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
constexpr const char* kLibrarySheets[] = {"button.css", "switch.css", "checkbox.css", "icon.css",
                                          "layout.css"};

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
    for (const char* sheet :
         {"ui/app.css", "ui/cards.css", "ui/table.css", "ui/variant/rows.css"}) {
        const std::string part = read_text(sheet);
        if (part.empty()) {
            return {};
        }
        css += part + "\n";
    }
    return css;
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
    bool d3d12 = false;
    bool d3d11 = false;
    bool vsync = true;
    int bench = 0;
    std::string bench_only;
    std::string search;
    std::string type_text;
    std::string shot_path;
    std::vector<std::array<float, 3>> script; // x, y, 1 = click and 0 = hover
    const auto point = [](const char* text, float kind) {
        float x = 0.0F;
        float y = 0.0F;
        x = static_cast<float>(std::atof(text));
        const char* comma = std::strchr(text, ',');
        y = comma != nullptr ? static_cast<float>(std::atof(comma + 1)) : 0.0F;
        return std::array<float, 3>{x, y, kind};
    };
    for (int index = 1; index < argc; ++index) {
        std::string arg(argv[index]);
        // gui-bench's command line (apps/shared/cli.rs): `--scenario NAME` and `--rows N`, each
        // also as
        // `--option=value`. Only the `app` scenario exists here; `list` (the virtual list) does
        // not.
        std::string inline_value;
        if (const std::size_t equals = arg.find('=');
            equals != std::string::npos &&
            (arg.rfind("--scenario=", 0) == 0 || arg.rfind("--rows=", 0) == 0)) {
            inline_value = arg.substr(equals + 1);
            arg.resize(equals);
        }
        if (arg == "--scenario") {
            const std::string name = !inline_value.empty() ? inline_value
                                     : index + 1 < argc    ? std::string(argv[++index])
                                                           : std::string();
            if (name != "app") {
                std::cerr << "guibench: unknown scenario '" << name
                          << "'; only 'app' is implemented (no virtual-list scenario)\n";
                return 2;
            }
            continue;
        }
        if (arg == "--rows" && !inline_value.empty()) {
            rows = std::atoi(inline_value.c_str());
            continue;
        }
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
        } else if (arg == "--no-vsync") {
            vsync = false; // MAILBOX where the driver offers it (an A/B check for resize)
        } else if (arg == "--live-ticks" && value) {
            live_ticks = std::atoi(argv[++index]);
        } else if (arg == "--click" && value) {
            script.push_back(point(argv[++index], 1.0F));
        } else if (arg == "--shot" && value) {
            shot_path = argv[++index];
        } else if (arg == "--type" && value) {
            type_text = argv[++index];
        } else if (arg == "--scroll" && value) {
            // X,Y,DY: a wheel step of DY px over (X, Y); the sign is the platform's wheel delta
            auto step = point(argv[++index], 2.0F);
            const char* second = std::strchr(std::strchr(argv[index], ',') + 1, ',');
            step[2] = second != nullptr ? static_cast<float>(std::atof(second + 1)) : 0.0F;
            script.push_back({step[0], step[1], -1000.0F - step[2]});
        } else if (arg == "--bench" && value) {
            bench = std::atoi(argv[++index]);
        } else if (arg == "--bench-only" && value) {
            bench_only = argv[++index];
        } else if (arg == "--hover" && value) {
            script.push_back(point(argv[++index], 0.0F));
        } else if (arg == "--compare") {
            compare = true;
        } else if (arg == "--sort") {
            sort = true;
        } else if (arg == "--menu") {
            menu = true;
        } else if (arg == "--live") {
            live = true;
        } else if (arg == "--d3d12") {
            d3d12 = true;
        } else if (arg == "--d3d11") {
            d3d11 = true;
        } else {
            std::cerr << "usage: guibench [--scenario app] [--rows N] [--frames N] [--live] "
                         "[--capture out.png] "
                         "[--nav I] [--segment I] [--compare] [--uncheck K] [--search TEXT] "
                         "[--sort] [--live-ticks N] [--menu] [--click X,Y] [--hover X,Y] [--width "
                         "W] [--height H] "
                         "[--font PATH] [--d3d12] [--d3d11]\n";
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

    // The check mark of the Checkbox is a library Icon: a vector asset the generated bundle embeds.
    const tessera::ui::assets::AssetBundle vector_bundle = guibench::gen::vector_assets::bundle();
    tessera::app::WindowOptions options;
    options.vector_assets = &vector_bundle;
    if (!shot_path.empty()) {
        options.runtime.frame_target = tessera::FrameTargetMode::Always; // makes --shot possible
    }
    options.vsync = vsync;
    options.title = "Acme Analytics";
    options.width = static_cast<std::uint32_t>(width);
    options.height = static_cast<std::uint32_t>(height);
    options.font_path = font;
    options.extra_font_paths = {kFontSemiBold, kFontBold};

    // The media-independent prepared sheet (issue #1251): the window and capture paths resolve it
    // against their own rectangle and re-resolve it on a breakpoint-crossing resize.
    const tessera::ui::style::PreparedStyleSheet sheet =
        tessera::ui::style::prepare_stylesheet(css);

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
        shot.vector_assets = &vector_bundle;
        shot.configure_host = [](tessera::app::AppHost& host) { configure_theme(host); };
        const auto frame = tessera::app::capture_frame(root, sheet, shot);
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
    if (d3d12) {
        device_options.backend = tessera::rendering::rhi::Backend::D3D12;
    }
    if (d3d11) {
        device_options.backend = tessera::rendering::rhi::Backend::D3D11;
    }
    tessera::app::WindowDevice group(device_options);
    if (!group.available()) {
        std::cout << "guibench: skipped ("
                  << (d3d11   ? "D3D11"
                      : d3d12 ? "D3D12"
                              : "Vulkan")
                  << " device unavailable)\n";
        return 0;
    }
    tessera::app::WindowHost host(root, sheet, options, group, &scheduler);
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
            live_timer = timers.schedule_periodic(clock.now_seconds() + kLiveIntervalSeconds,
                                                  kLiveIntervalSeconds, [&] {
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
    if (!script.empty() || !type_text.empty()) {
        const auto pointer = [&](tessera::ui::InputEventType type, float x, float y) {
            tessera::ui::InputEvent event;
            event.type = type;
            event.x = x;
            event.y = y;
            event.pointer_id = 1;
            event.pointer_kind = tessera::ui::PointerKind::Mouse;
            event.button = type == tessera::ui::InputEventType::PointerMove
                               ? tessera::ui::PointerButton::None
                               : tessera::ui::PointerButton::Left;
            event.is_primary = true;
            host.post_input(event);
            (void)host.run(2);
        };
        (void)host.run(2); // the first layout
        for (const auto& step : script) {
            pointer(tessera::ui::InputEventType::PointerMove, step[0], step[1]);
            if (step[2] < -500.0F) {
                tessera::ui::InputEvent wheel;
                wheel.type = tessera::ui::InputEventType::Wheel;
                wheel.x = step[0];
                wheel.y = step[1];
                wheel.dy = -1000.0F - step[2];
                wheel.pointer_id = 1;
                wheel.pointer_kind = tessera::ui::PointerKind::Mouse;
                wheel.is_primary = true;
                host.post_input(wheel);
                (void)host.run(3);
            } else if (step[2] > 0.5F) {
                pointer(tessera::ui::InputEventType::PointerDown, step[0], step[1]);
                pointer(tessera::ui::InputEventType::PointerUp, step[0], step[1]);
            }
        }
        for (const char c : type_text) { // typed into the field the last --click focused
            tessera::ui::InputEvent event;
            event.type = tessera::ui::InputEventType::Text;
            event.text_codepoint = static_cast<unsigned char>(c);
            host.post_input(event);
            (void)host.run(2);
        }
        const guibench::Info& info = service.info().get();
        std::cout << "guibench: page=" << info.page << " compare=" << info.compare
                  << " live=" << info.live << " menu=" << info.menu << " sorted=" << info.sorted
                  << " shown=" << info.shown << " search='" << info.search << "'\n";
    }
    if (!shot_path.empty()) {
        // The persistent frame target is the only readback of a live window (ADR-083).
        (void)host.run(2);
        const auto frame = host.capture_frame_target();
        if (!frame) {
            std::cout << "guibench: no frame target to read back\n";
        } else {
            tessera::harness::RgbaImage image;
            image.width = frame->width;
            image.height = frame->height;
            image.rgba = frame->rgba;
            const auto png = tessera::harness::encode_png(image);
            std::ofstream out(shot_path, std::ios::binary | std::ios::trunc);
            if (png) {
                out.write(png->data(), static_cast<std::streamsize>(png->size()));
            }
        }
    }
    if (bench > 0) {
        guibench::run_bench(host, root, service, bench, bench_only);
        host.set_input_hook(nullptr);
        tessera::ui::detach_behaviors_of(app);
        group.loop().set_timer_queue(nullptr);
        return 0;
    }
    const tessera::app::WindowFrameStats stats = host.run(static_cast<std::uint32_t>(frames));
    std::cout << "guibench: frames=" << stats.frames << " presented=" << stats.presented
              << " live_ticks=" << service.ticks() << "\n";
    host.set_input_hook(nullptr);
    tessera::ui::detach_behaviors_of(app);
    group.loop().set_timer_queue(nullptr);
    return 0;
}
