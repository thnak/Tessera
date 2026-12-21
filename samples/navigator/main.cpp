// SPDX-License-Identifier: MIT
//
// navigator: the TSX component `App` (App.tsx) holds `<Navigator effect="slide">` and two routes
// (ADR-152); this file owns the route table, the controller and the window.
//
//   navigator_demo --windowed [--frames N]   interactive window
//   navigator_demo --auto OUT_DIR            hidden window, scripted clicks and a manual clock;
//                                            writes before/mid/after PNGs and fails unless the
//                                            route changed through a composed slide transition

#include "App.hpp"
#include "stb_image_write.h"
#include "tessera/app/window.hpp"
#include "tessera/appfw/navigation_route.hpp"
#include "tessera/appfw/navigation_stack.hpp"
#include "tessera/appfw/router_service.hpp"
#include "tessera/appfw/service_context.hpp"
#include "tessera/appfw/view_transition_host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <expected>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#ifndef TESSERA_SAMPLE_FONT
#define TESSERA_SAMPLE_FONT "tests/fixtures/fonts/NotoSans-Regular.ttf"
#endif

namespace {

using tessera::app::CapturedFrame;
using tessera::app::WindowHost;
using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::Node;

constexpr std::uint32_t kWidth = 360;
constexpr std::uint32_t kHeight = 240;

tessera::ui::style::CompiledStyleSheet sheet() {
    return tessera::ui::style::compile_stylesheet(R"(
View { display: flex; flex-direction: column; }
.shell { width: 360px; height: 240px; }
.screen { width: 360px; height: 240px; padding: 28px; }
.home { background-color: #f4f1ea; }
.about { background-color: #101826; }
.title { font-size: 34px; margin-bottom: 20px; }
.home .title { color: #1b2430; }
.about .title { color: #f4f1ea; }
.go { width: 170px; height: 38px; border-radius: 8px; background-color: #2563eb; color: #ffffff; }
.go:hover { background-color: #1d4ed8; }
)");
}

tessera::appfw::RouteDef page(std::string id, std::string path) {
    tessera::appfw::RouteDef route;
    route.id = std::move(id);
    route.path = std::move(path);
    return route;
}

// The window's route state: one table, one controller and the router service the TSX resolves.
struct Routing {
    explicit Routing(tessera::ui::UpdateScheduler& scheduler)
        : table(make_table()),
          controller(table, scheduler),
          router(controller, scheduler) {
        (void)services.provide<tessera::appfw::RouterService>(router);
        (void)services.freeze();
        (void)controller.push("/");
        (void)controller.commit(); // the baseline: no transition from an unknown screen
    }

    static tessera::appfw::RouteTable make_table() {
        tessera::appfw::RouteTableConfig config;
        config.routes.push_back(page("home", "/"));
        config.routes.push_back(page("about", "/about"));
        config.routes.push_back(page("not_found", "/not-found"));
        config.not_found_route = "not_found";
        config.initial_route = "home";
        config.max_path_segments = 8;
        config.max_params = 4;
        auto created = tessera::appfw::RouteTable::create(std::move(config));
        if (!created) {
            std::cerr << "navigator: the route table is invalid\n";
            std::exit(1);
        }
        return std::move(*created);
    }

    tessera::appfw::RouteTable table;
    tessera::appfw::NavController controller;
    tessera::appfw::NavRouterService router;
    tessera::appfw::ServiceContext services;
};

struct Scene {
    explicit Scene(tessera::ui::UpdateScheduler& scheduler)
        : routing(scheduler) {
        app.build(root);
        app.attach_scheduler(scheduler);
        app.mount(routing.services);
    }
    Node root{900};
    Routing routing;
    nav_sample::App app;
};

Node* find_kind(Node& node, std::string_view kind) {
    if (node.element_kind() == kind) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (Node* found = find_kind(*child, kind)) {
            return found;
        }
    }
    return nullptr;
}

InputEvent pointer(InputEventType type, float x, float y) {
    InputEvent event;
    event.type = type;
    event.x = x;
    event.y = y;
    event.pointer_id = 0;
    event.pointer_kind = tessera::ui::PointerKind::Mouse;
    event.button = tessera::ui::PointerButton::Left;
    event.is_primary = true;
    return event;
}

bool write_png(const std::string& path, const CapturedFrame& frame) {
    std::vector<std::uint8_t> rgba = frame.rgba; // BGRA on desktop surfaces; PNG wants RGBA
    for (std::size_t i = 0; i + 3 < rgba.size(); i += 4) {
        std::swap(rgba[i], rgba[i + 2]);
    }
    return stbi_write_png(path.c_str(), static_cast<int>(frame.width),
                          static_cast<int>(frame.height), 4, rgba.data(),
                          static_cast<int>(frame.width) * 4) != 0;
}

// The share of pixels whose luma is above `light` / below `dark`.
struct Shares {
    double light = 0.0;
    double dark = 0.0;
};
Shares shares(const CapturedFrame& frame) {
    std::size_t light = 0;
    std::size_t dark = 0;
    const std::size_t pixels = static_cast<std::size_t>(frame.width) * frame.height;
    for (std::size_t i = 0; i < pixels; ++i) {
        const int luma = (frame.rgba[i * 4] + frame.rgba[i * 4 + 1] + frame.rgba[i * 4 + 2]) / 3;
        light += luma > 150 ? 1U : 0U;
        dark += luma < 80 ? 1U : 0U;
    }
    return {static_cast<double>(light) / static_cast<double>(pixels),
            static_cast<double>(dark) / static_cast<double>(pixels)};
}

tessera::app::WindowOptions options(tessera::runtime::Clock* clock, bool visible) {
    tessera::app::WindowOptions result;
    result.title = "Tessera navigator";
    result.width = kWidth;
    result.height = kHeight;
    result.visible = visible;
    result.vsync = true;
    result.font_path = TESSERA_SAMPLE_FONT;
    result.view_transition_clock = clock;
    return result;
}

// The window loop offers no frame-boundary hook for the controller yet (samples/notes commits in a
// wrapper); committing at the start of each frame is the same instant for an input-driven change.
void commit_routes(void* user) {
    (void)static_cast<Routing*>(user)->controller.commit();
}

void connect(WindowHost& host, Routing& routing) {
    routing.router.attach_view_transitions(
        host.services().find<tessera::appfw::ViewTransitionHost>());
    host.set_frame_hook(&commit_routes, &routing);
}

int run_windowed(std::uint32_t frames) {
    tessera::ui::UpdateScheduler scheduler;
    Scene scene(scheduler);
    WindowHost host(scene.root, sheet(), options(nullptr, true), &scheduler);
    if (!host.available()) {
        std::cout << "navigator: skipped (no window backend or presentation surface)\n";
        return 0;
    }
    connect(host, scene.routing);
    const tessera::app::WindowFrameStats stats = host.run(frames);
    std::cout << "navigator: frames=" << stats.frames << " presented=" << stats.presented << "\n";
    return 0;
}

bool pump_present(WindowHost& host) {
    const std::uint32_t before = host.stats().presented;
    for (int attempt = 0; attempt < 200; ++attempt) {
        (void)host.pump_once();
        if (host.stats().presented > before) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}

void click_button(WindowHost& host, Node& root) {
    Node* button = find_kind(root, "Button");
    if (button == nullptr) {
        return;
    }
    const auto box = button->world_bounds();
    const float x = box.x + box.width * 0.5F;
    const float y = box.y + box.height * 0.5F;
    (void)host.post_input(pointer(InputEventType::PointerDown, x, y));
    (void)host.post_input(pointer(InputEventType::PointerUp, x, y));
}

int run_auto(const std::string& out_dir) {
    tessera::ui::UpdateScheduler scheduler;
    Scene scene(scheduler);
    tessera::runtime::ManualClock clock(0.0);
    auto opts = options(&clock, false);
    opts.runtime.frame_target = tessera::FrameTargetMode::Always;
    opts.runtime.adaptive_quality = false;
    WindowHost host(scene.root, sheet(), opts, &scheduler);
    if (!host.available()) {
        std::cout << "navigator: skipped (no window backend or presentation surface)\n";
        return 0;
    }
    connect(host, scene.routing);
    if (!pump_present(host)) {
        std::cerr << "navigator: the first frame never presented\n";
        return 1;
    }
    // The transition program is pre-warmed on a worker after the first frame (ADR-145).
    for (int warm = 0; warm < 60; ++warm) {
        (void)host.pump_once();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    const std::optional<CapturedFrame> before = host.capture_frame_target();
    if (!before) {
        std::cerr << "navigator: no frame target\n";
        return 1;
    }
    click_button(host, scene.root);

    std::optional<CapturedFrame> mid;
    for (int step = 0; step < 8; ++step) {
        (void)pump_present(host);
        clock.advance(0.08);
        if (step == 2) {
            mid = host.capture_frame_target();
        }
    }
    (void)pump_present(host);
    const std::optional<CapturedFrame> after = host.capture_frame_target();
    if (!mid || !after) {
        std::cerr << "navigator: capture failed\n";
        return 1;
    }
    (void)write_png(out_dir + "/nav_before.png", *before);
    (void)write_png(out_dir + "/nav_mid.png", *mid);
    (void)write_png(out_dir + "/nav_after.png", *after);

    const Shares first = shares(*before);
    const Shares between = shares(*mid);
    const Shares last = shares(*after);
    const tessera::appfw::NavEntry* active = scene.routing.controller.active();
    std::cout << "navigator: route=" << (active != nullptr ? active->route_id : "none")
              << " light/dark before=" << first.light << "/" << first.dark
              << " mid=" << between.light << "/" << between.dark << " after=" << last.light << "/"
              << last.dark << "\n";
    if (active == nullptr || active->route_id != "about") {
        std::cerr << "navigator: the click did not navigate to About\n";
        return 1;
    }
    if (!(first.light > 0.8 && last.dark > 0.8)) {
        std::cerr << "navigator: the screens did not switch\n";
        return 1;
    }
    if (!(between.light > 0.1 && between.dark > 0.1)) {
        std::cerr << "navigator: the middle frame does not show both screens\n";
        return 1;
    }
    std::cout << "navigator: ok\n";
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    for (int index = 1; index < argc; ++index) {
        const std::string_view arg = argv[index];
        if (arg == "--auto" && index + 1 < argc) {
            return run_auto(argv[index + 1]);
        }
        if (arg == "--windowed") {
            std::uint32_t frames = 0;
            if (index + 2 < argc && std::string_view(argv[index + 1]) == "--frames") {
                frames = static_cast<std::uint32_t>(std::atoi(argv[index + 2]));
            }
            return run_windowed(frames);
        }
    }
    std::cerr << "usage: navigator_demo --windowed [--frames N] | --auto OUT_DIR\n";
    return 2;
}
