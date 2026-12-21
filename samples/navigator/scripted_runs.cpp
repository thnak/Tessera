// SPDX-License-Identifier: MIT

#include "navigator_harness.hpp"
#include "scripted_runs.hpp"

#include <algorithm>
#include <chrono>
#include <iostream>
#include <optional>
#include <string>
#include <thread>

namespace nav_demo {

using tessera::app::CapturedFrame;
using tessera::app::WindowHost;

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

} // namespace nav_demo
