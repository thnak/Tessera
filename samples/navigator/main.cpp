// SPDX-License-Identifier: MIT
//
// navigator: the TSX component `App` (App.tsx) is a photo gallery under `<Navigator>` (ADR-152);
// navigator_harness.cpp owns the route table, the controller and the window options.
//
//   navigator_demo --windowed [--frames N]   interactive window
//   navigator_demo --auto OUT_DIR            hidden window, scripted clicks and a manual clock;
//                                            writes before/mid/after PNGs and fails unless the
//                                            route changed through a composed transition
//   navigator_demo --stress OUT_DIR          taps at varying moments, mid-transition too
//   navigator_demo --live OUT_DIR            the taps on the real clock, then a settle period
//   navigator_demo --hammer OUT_DIR [TAPS]   TAPS (300) clicks on Next 2-120 ms apart on the real
//                                            clock; fails unless one more click changes the page
//
// Add --validate, --no-groups or --no-transition to any mode.

#include "navigator_harness.hpp"
#include "scripted_runs.hpp"

#include <cstdint>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

namespace {

using namespace nav_demo;
using tessera::app::CapturedFrame;
using tessera::app::WindowHost;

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
        nav_demo::g_validate =
            nav_demo::g_validate || std::string_view(argv[index]) == "--validate";
        nav_demo::g_no_transition =
            nav_demo::g_no_transition || std::string_view(argv[index]) == "--no-transition";
        nav_demo::g_no_groups =
            nav_demo::g_no_groups || std::string_view(argv[index]) == "--no-groups";
    }
    for (int index = 1; index < argc; ++index) {
        const std::string_view arg = argv[index];
        if (arg == "--auto" && index + 1 < argc) {
            return run_auto(argv[index + 1]);
        }
        if (arg == "--live" && index + 1 < argc) {
            return nav_demo::run_live(argv[index + 1]);
        }
        if (arg == "--hammer" && index + 1 < argc) {
            const int count = index + 2 < argc ? std::atoi(argv[index + 2]) : 0;
            return nav_demo::run_hammer(argv[index + 1], count > 0 ? count : 300);
        }
        if (arg == "--stress" && index + 1 < argc) {
            return nav_demo::run_stress(argv[index + 1]);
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
