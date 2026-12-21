// SPDX-License-Identifier: MIT
//
// navigator: the TSX component `App` (App.tsx) holds `<Navigator effect="slide">` and two routes
// (ADR-152); this file owns the route table, the controller and the window.
//
//   navigator_demo --windowed [--frames N]   interactive window
//   navigator_demo --auto OUT_DIR            hidden window, scripted clicks and a manual clock;
//                                            writes before/mid/after PNGs and fails unless the
//                                            route changed through a composed slide transition
//   navigator_demo --hammer OUT_DIR [TAPS]   real clock, TAPS (300) clicks on Next 2-120 ms apart,
//   then
//                                            fails unless one more click still changes the page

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

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <exception>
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

constexpr std::uint32_t kWidth = 420;
constexpr std::uint32_t kHeight = 560;

tessera::ui::style::CompiledStyleSheet sheet() {
    return tessera::ui::style::compile_stylesheet(R"(
View { display: flex; flex-direction: column; }
.shell { width: 420px; height: 560px; background-color: #0f1623; }
.screen { width: 420px; height: 560px; padding: 20px; }
.heading { font-size: 28px; color: #f4f1ea; margin-bottom: 16px; }
.card { flex-direction: row; width: 380px; height: 96px; margin-bottom: 12px; padding: 8px; border-radius: 12px; background-color: #1b2536; }
.thumb { width: 80px; height: 80px; border-radius: 8px; }
.meta { margin-left: 14px; justify-content: center; }
.name { align-self: flex-start; font-size: 20px; color: #f4f1ea; }
.sub { font-size: 13px; color: #8da0bd; margin-top: 4px; }
.thumb-a { background-color: #1fb58a; }
.thumb-b { background-color: #ef7d57; }
.thumb-c { background-color: #3c6fd1; }
.detail { background-color: #0f1623; }
.banner { width: 380px; height: 220px; border-radius: 14px; }
.headline { align-self: flex-start; font-size: 34px; color: #f4f1ea; margin-top: 16px; }
.body { width: 380px; font-size: 14px; color: #8da0bd; margin-top: 8px; }
.actions { width: 380px; flex-direction: row; margin-top: 28px; justify-content: space-between; align-items: center; }
.back { width: 96px; height: 40px; border-radius: 8px; background-color: #2563eb; color: #ffffff; }
.next { flex-direction: row; align-items: center; padding: 8px; border-radius: 12px; background-color: #1b2536; }
.chip { width: 56px; height: 56px; border-radius: 8px; }
.nexttext { font-size: 15px; color: #f4f1ea; margin-left: 12px; }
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
        config.routes.push_back(page("a", "/a"));
        config.routes.push_back(page("b", "/b"));
        config.routes.push_back(page("c", "/c"));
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
    // The frame target keeps the swapchain's channel order; PNG wants RGBA.
    std::vector<std::uint8_t> rgba = frame.rgba;
    for (std::size_t i = 0; frame.bgra && i + 3 < rgba.size(); i += 4) {
        std::swap(rgba[i], rgba[i + 2]);
    }
    return stbi_write_png(path.c_str(), static_cast<int>(frame.width),
                          static_cast<int>(frame.height), 4, rgba.data(),
                          static_cast<int>(frame.width) * 4) != 0;
}

// Set by --validate: the Khronos validation layer with synchronization validation.
bool g_validate = false;
// Set by --no-groups: shared elements off, to tell the group path from the root path.
bool g_no_groups = false;
// Set by --no-transition: no view-transition host on the router, plain route changes.
bool g_no_transition = false;

tessera::app::WindowOptions options(tessera::runtime::Clock* clock, bool visible) {
    tessera::app::WindowOptions result;
    result.title = "Tessera navigator";
    result.width = kWidth;
    result.height = kHeight;
    result.visible = visible;
    result.validation = g_validate;
    if (g_no_groups) {
        result.runtime.view_transition_max_shared_elements = 0;
    }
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
    if (!g_no_transition) {
        routing.router.attach_view_transitions(
            host.services().find<tessera::appfw::ViewTransitionHost>());
    }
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
    std::cout << "navigator: frames=" << stats.frames << " presented=" << stats.presented
              << " stalled=" << stats.stalled << " recovered=" << stats.recovered
              << " recovery_attempts=" << stats.recovery_attempts << "\n";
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

// The `index`th element of `kind` in document order, or null.
Node* nth_kind(Node& node, std::string_view kind, int& index) {
    if (node.element_kind() == kind && index-- == 0) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (Node* found = nth_kind(*child, kind, index)) {
            return found;
        }
    }
    return nullptr;
}

// Presses the second Text of the gallery (the first card's title): the press bubbles to the card.
void click_first_card(WindowHost& host, Node& root) {
    int index = 1;
    Node* title = nth_kind(root, "Text", index);
    if (title == nullptr) {
        return;
    }
    const auto box = title->world_bounds();
    // Input arrives in window pixels; the scene is laid out in logical ones.
    const float scale = host.stats().device_scale > 0.0F ? host.stats().device_scale : 1.0F;
    const float x = (box.x + box.width * 0.5F) * scale;
    const float y = (box.y + box.height * 0.5F) * scale;
    (void)host.post_input(pointer(InputEventType::PointerDown, x, y));
    (void)host.post_input(pointer(InputEventType::PointerUp, x, y));
}

// The share of pixels that differ between two frames of one size.
double changed_share(const CapturedFrame& left, const CapturedFrame& right) {
    if (left.rgba.size() != right.rgba.size() || left.rgba.empty()) {
        return 0.0;
    }
    std::size_t changed = 0;
    const std::size_t pixels = left.rgba.size() / 4;
    for (std::size_t i = 0; i < pixels; ++i) {
        int delta = 0;
        for (std::size_t channel = 0; channel < 3; ++channel) {
            const int a = left.rgba[i * 4 + channel];
            const int b = right.rgba[i * 4 + channel];
            delta += a > b ? a - b : b - a;
        }
        changed += delta > 24 ? 1U : 0U;
    }
    return static_cast<double>(changed) / static_cast<double>(pixels);
}

void click_at(WindowHost& host, float x, float y) {
    const float scale = host.stats().device_scale > 0.0F ? host.stats().device_scale : 1.0F;
    x *= scale;
    y *= scale;
    (void)host.post_input(pointer(InputEventType::PointerDown, x, y));
    (void)host.post_input(pointer(InputEventType::PointerUp, x, y));
}

// Clicks cards, Back and Next at varying moments, including in the middle of a transition, so an
// interrupted transition is exercised. Each round keeps one capture to inspect.
int run_stress(const std::string& out_dir) {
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
    (void)pump_present(host);
    for (int warm = 0; warm < 60; ++warm) {
        (void)host.pump_once();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    struct Tap {
        float x;
        float y;
        int frames;
    };
    const Tap taps[] = {{150, 120, 9}, {60, 412, 9},   {150, 245, 2}, {60, 412, 2},  {150, 120, 0},
                        {60, 412, 1},  {150, 245, 4},  {300, 412, 9}, {60, 412, 9},  {150, 370, 1},
                        {60, 412, 1},  {150, 120, 12}, {300, 412, 3}, {300, 412, 3}, {60, 412, 12}};
    int round = 0;
    for (const Tap& tap : taps) {
        click_at(host, tap.x, tap.y);
        for (int step = 0; step < tap.frames; ++step) {
            (void)pump_present(host);
            clock.advance(0.08);
        }
        (void)pump_present(host);
        if (const auto frame = host.capture_frame_target()) {
            (void)write_png(out_dir + "/stress" + std::to_string(round) + ".png", *frame);
        }
        ++round;
    }
    std::cout << "navigator: stress ok\n";
    return 0;
}

// The same taps on the real clock at about 5 per second, pumping continuously, then a settle
// period: a transition that never ends or a loop that stopped asking for frames shows up as a
// final frame that is not a finished page.
int run_live(const std::string& out_dir) {
    tessera::ui::UpdateScheduler scheduler;
    Scene scene(scheduler);
    auto opts = options(nullptr, true);
    opts.runtime.frame_target = tessera::FrameTargetMode::Always;
    WindowHost host(scene.root, sheet(), opts, &scheduler);
    if (!host.available()) {
        std::cout << "navigator: skipped (no window backend or presentation surface)\n";
        return 0;
    }
    connect(host, scene.routing);
    double longest_ms = 0.0;
    int slow_ticks = 0;
    const auto run_for = [&](std::chrono::milliseconds span, auto&& on_tick) {
        const auto end = std::chrono::steady_clock::now() + span;
        while (std::chrono::steady_clock::now() < end) {
            on_tick();
            const auto start = std::chrono::steady_clock::now();
            (void)host.pump_once();
            const double ms =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                    .count();
            longest_ms = std::max(longest_ms, ms);
            slow_ticks += ms > 50.0 ? 1 : 0;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    };
    run_for(std::chrono::milliseconds(600), [] {});
    // Open a photo, then press Next over and over (the chip at the bottom right), then Back.
    const float taps[][2] = {{150, 120}, {300, 412}, {300, 412}, {300, 412}, {300, 412},
                             {300, 412}, {300, 412}, {300, 412}, {300, 412}, {300, 412},
                             {300, 412}, {300, 412}, {60, 412},  {60, 412},  {60, 412}};
    int tapped = 0;
    for (const auto& tap : taps) {
        click_at(host, tap[0], tap[1]);
        run_for(std::chrono::milliseconds(200), [] {});
        if (const auto frame = host.capture_frame_target()) {
            (void)write_png(out_dir + "/live" + std::to_string(tapped) + ".png", *frame);
        }
        ++tapped;
    }
    const std::uint32_t before = host.stats().presented;
    std::uint32_t last_seen = before;
    for (int second = 0; second < 8; ++second) {
        run_for(std::chrono::milliseconds(1000), [] {});
        const std::uint32_t now_presented = host.stats().presented;
        const tessera::appfw::NavEntry* now_active = scene.routing.controller.active();
        std::cout << "navigator: settle second " << second << " presented "
                  << (now_presented - last_seen)
                  << " route=" << (now_active != nullptr ? now_active->route_id : "none") << "\n";
        last_seen = now_presented;
        if (const auto frame = host.capture_frame_target()) {
            (void)write_png(out_dir + "/settle" + std::to_string(second) + ".png", *frame);
        }
    }
    const std::uint32_t after = host.stats().presented;
    if (const auto frame = host.capture_frame_target()) {
        (void)write_png(out_dir + "/live_final.png", *frame);
    }
    const tessera::appfw::NavEntry* active = scene.routing.controller.active();
    std::cout << "navigator: live route=" << (active != nullptr ? active->route_id : "none")
              << " presented during settle=" << (after - before) << " longest pump=" << longest_ms
              << "ms slow(>50ms)=" << slow_ticks << "\n";
    return 0;
}

// Clicks Next as fast as a frantic user (3-120 ms apart) on the real clock, settles, then checks
// that one more click still changes the screen: a transition left queued for ever keeps the route's
// component updates from ever running, so the page stops following the route.
int run_hammer(const std::string& out_dir, int count) {
    tessera::ui::UpdateScheduler scheduler;
    Scene scene(scheduler);
    auto opts = options(nullptr, true);
    opts.runtime.frame_target = tessera::FrameTargetMode::Always;
    WindowHost host(scene.root, sheet(), opts, &scheduler);
    if (!host.available()) {
        std::cout << "navigator: skipped (no window backend or presentation surface)\n";
        return 0;
    }
    connect(host, scene.routing);
    const auto pump_for = [&](std::chrono::milliseconds span) {
        const auto end = std::chrono::steady_clock::now() + span;
        do {
            (void)host.pump_once();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        } while (std::chrono::steady_clock::now() < end);
    };
    const auto report = [&](const char* tag) {
        const auto& vt = host.host().view_transitions();
        const tessera::appfw::NavEntry* active = scene.routing.controller.active();
        std::cout << "navigator: " << tag
                  << " route=" << (active != nullptr ? active->route_id : "none")
                  << " vt_state=" << static_cast<int>(vt.state()) << " pending=" << vt.has_pending()
                  << " resolutions=" << vt.has_pending_resolutions()
                  << " presented=" << host.stats().presented
                  << " depth=" << scene.routing.controller.depth()
                  << " last_error=" << static_cast<int>(scene.routing.router.last_error()) << "\n";
    };
    pump_for(std::chrono::milliseconds(600));
    click_at(host, 150, 120);
    pump_for(std::chrono::milliseconds(500));
    report("opened");
    const int gaps[] = {3, 7, 15, 30, 60, 120, 5, 10, 20, 2};
    for (int tap = 0; tap < count; ++tap) {
        click_at(host, 300, 412);
        pump_for(std::chrono::milliseconds(gaps[tap % 10]));
        if (tap % 50 == 49) {
            report("tapping");
        }
    }
    pump_for(std::chrono::milliseconds(2000));
    report("settled");
    const auto before = host.capture_frame_target();
    const std::string route_before = scene.routing.controller.active()->route_id;
    click_at(host, 300, 412);
    pump_for(std::chrono::milliseconds(1500));
    report("one more Next");
    const auto after = host.capture_frame_target();
    if (before) {
        (void)write_png(out_dir + "/hammer_before.png", *before);
    }
    if (after) {
        (void)write_png(out_dir + "/hammer_after.png", *after);
    }
    const double changed = before && after ? changed_share(*before, *after) : 0.0;
    const std::string route_after = scene.routing.controller.active()->route_id;
    std::cout << "navigator: hammer route " << route_before << " -> " << route_after
              << " changed pixels=" << changed << "\n";
    if (route_before == route_after || !(changed > 0.02)) {
        std::cerr << "navigator: after the hammering a click no longer changes the page\n";
        return 1;
    }
    std::cout << "navigator: hammer ok\n";
    return 0;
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
    click_first_card(host, scene.root);

    std::optional<CapturedFrame> mid;
    for (int step = 0; step < 8; ++step) {
        (void)pump_present(host);
        clock.advance(0.08);
        if (step == 2) {
            mid = host.capture_frame_target();
        }
        if (const auto frame = host.capture_frame_target()) {
            (void)write_png(out_dir + "/nav_step" + std::to_string(step) + ".png", *frame);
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

    const double mid_vs_before = changed_share(*mid, *before);
    const double mid_vs_after = changed_share(*mid, *after);
    const double before_vs_after = changed_share(*before, *after);
    const tessera::appfw::NavEntry* active = scene.routing.controller.active();
    std::cout << "navigator: route=" << (active != nullptr ? active->route_id : "none")
              << " changed pixels: before/after=" << before_vs_after
              << " mid/before=" << mid_vs_before << " mid/after=" << mid_vs_after << "\n";
    if (active == nullptr || active->route_id != "a") {
        std::cerr << "navigator: the click did not open the first photo\n";
        return 1;
    }
    if (!(before_vs_after > 0.05)) {
        std::cerr << "navigator: the screens did not switch\n";
        return 1;
    }
    if (!(mid_vs_before > 0.02 && mid_vs_after > 0.02)) {
        std::cerr << "navigator: the middle frame is not a transition frame\n";
        return 1;
    }
    std::cout << "navigator: ok\n";
    return 0;
}

} // namespace

// A fail-fast (0xc0000409) hides the exception that caused it; print it before the process dies.
void report_terminate() {
    if (const std::exception_ptr failure = std::current_exception()) {
        try {
            std::rethrow_exception(failure);
        } catch (const std::exception& error) {
            std::cerr << "navigator: terminate: " << error.what() << "\n";
        } catch (...) {
            std::cerr << "navigator: terminate: unknown exception\n";
        }
    } else {
        std::cerr << "navigator: terminate without an exception\n";
    }
    std::cerr.flush();
    std::abort();
}

int main(int argc, char** argv) {
    std::set_terminate(&report_terminate);
    for (int index = 1; index < argc; ++index) {
        g_validate = g_validate || std::string_view(argv[index]) == "--validate";
        g_no_transition = g_no_transition || std::string_view(argv[index]) == "--no-transition";
        g_no_groups = g_no_groups || std::string_view(argv[index]) == "--no-groups";
    }
    for (int index = 1; index < argc; ++index) {
        const std::string_view arg = argv[index];
        if (arg == "--auto" && index + 1 < argc) {
            return run_auto(argv[index + 1]);
        }
        if (arg == "--live" && index + 1 < argc) {
            return run_live(argv[index + 1]);
        }
        if (arg == "--hammer" && index + 1 < argc) {
            const int count = index + 2 < argc ? std::atoi(argv[index + 2]) : 0;
            return run_hammer(argv[index + 1], count > 0 ? count : 300);
        }
        if (arg == "--stress" && index + 1 < argc) {
            return run_stress(argv[index + 1]);
        }
        if (arg == "--windowed") {
            std::uint32_t frames = 0;
            if (index + 2 < argc && std::string_view(argv[index + 1]) == "--frames") {
                frames = static_cast<std::uint32_t>(std::atoi(argv[index + 2]));
            }
            return run_windowed(frames);
        }
    }
    std::cerr << "usage: navigator_demo --windowed [--frames N] | --auto OUT_DIR | --hammer "
                 "OUT_DIR [TAPS]\n";
    return 2;
}
