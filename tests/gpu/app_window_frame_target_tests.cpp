// SPDX-License-Identifier: MIT
//
// The ADR-083 persistent frame target on the real window path (`runtime.frameTarget`, follow-up 1).
// A hidden window plus a Vulkan swapchain is driven through WindowHost::pump_once():
//
//  1. with the switch on, a full-quality frame paints into the window's frame target and the same
//     submission copies it into the acquired image (RHI 1.25 copy into a swapchain image);
//  2. a forced adaptive render-scale downgrade still presents through its own resample, not the
//     frame target (the offscreen paths are folded in by a later slice);
//  3. after recovery the frames go through the frame target again.
//
// The run stays validation-clean with synchronization validation on, which is what proves the one
// shared target needs no per-slot copy: frame N+1's clear waits on frame N's copy read through the
// backend's barrier. Skips without a window backend, the validation layer, or a swapchain whose
// images accept a copy (`Swapchain::supports_copy_present()`).

#include "tessera/app/window.hpp"
#include "tessera/rendering/vulkan/vulkan_validation.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/compiled_stylesheet.hpp"

#include <chrono>
#include <cstdint>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <utility>

#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif

namespace {

using tessera::app::WindowDeviceState;
using tessera::app::WindowFrameStats;
using tessera::app::WindowHost;
using tessera::ui::Node;
using tessera::ui::PaintData;
using tessera::ui::style::compile_stylesheet;

constexpr std::uint32_t kMaxIterations = 300;
constexpr std::uint32_t kSteadyFrames = 6;

bool expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "app_window_frame_target: " << message << "\n";
    }
    return condition;
}

void set_label(Node& label, std::uint32_t iteration) {
    PaintData data;
    data.kind = tessera::ui::PaintKind::Text;
    data.text = "Frame target " + std::to_string(iteration);
    label.set_paint_data(std::move(data));
}

bool pump_until_presented(WindowHost& host, std::uint32_t presented_before, Node& label,
                          std::uint32_t& iteration) {
    for (std::uint32_t attempt = 0; attempt < kMaxIterations; ++attempt) {
        set_label(label, ++iteration);
        (void)host.pump_once();
        if (host.stats().presented > presented_before) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}

} // namespace

int main() {
    Node root(1);
    Node& label = root.add_child(std::make_unique<Node>(2));
    label.set_element_kind("Text");
    set_label(label, 0);

    tessera::app::WindowOptions options;
    options.title = "Tessera frame target";
    options.width = 320;
    options.height = 200;
    options.visible = false;
    options.font_path = TESSERA_TEST_FONT;
    options.validation = true;
    options.runtime.frame_target = true;
    options.runtime.frame_budget_ms = 16.0;
    options.runtime.render_scale = 1.0f;
    options.runtime.min_render_scale = 0.5f;

    bool steady_ok = true;
    bool downgraded_presented = false;
    bool restored_presented = false;
    std::uint32_t steady_target_frames = 0;
    std::uint32_t downgraded_target_delta = 0;
    std::uint32_t downgraded_scaled_delta = 0;
    std::uint32_t restored_target_delta = 0;
    std::uint32_t fallbacks = 0;
    std::uint32_t presented = 0;
    bool device_ready = false;
    bool stalled = false;
    {
        WindowHost host(root, compile_stylesheet("Text { font-size: 16px; }"), options);
        if (!host.available()) {
            std::cout << "app_window_frame_target: skipped (no window backend or presentation "
                         "surface)\n";
            return 0;
        }
        if (!tessera::rendering::vulkan::validation_active()) {
            std::cout << "app_window_frame_target: skipped (validation layer unavailable)\n";
            return 0;
        }
        std::uint32_t iteration = 0;
        const WindowFrameStats& stats = host.stats();
        (void)pump_until_presented(host, 0, label, iteration);
        if (stats.frame_target_frames == 0 && stats.frame_target_fallbacks == 0) {
            std::cout << "app_window_frame_target: skipped (the swapchain images accept no copy)\n";
            return 0;
        }
        for (std::uint32_t hit = 0; hit < 40; ++hit) {
            host.host().observe_frame_time_ms(1.0);
        }

        // 1. Steady full-quality frames: every presented frame went through the frame target.
        const std::uint32_t target_before = stats.frame_target_frames;
        for (std::uint32_t frame = 0; frame < kSteadyFrames; ++frame) {
            steady_ok = pump_until_presented(host, stats.presented, label, iteration) && steady_ok;
        }
        steady_target_frames = stats.frame_target_frames - target_before;

        // 2. A forced downgrade presents through the scaled resample, not the frame target.
        for (std::uint32_t miss = 0; miss < 4; ++miss) {
            host.host().observe_frame_time_ms(50.0);
        }
        const std::uint32_t target_at_downgrade = stats.frame_target_frames;
        const std::uint32_t scaled_at_downgrade = stats.scaled_frames;
        downgraded_presented = pump_until_presented(host, stats.presented, label, iteration);
        downgraded_target_delta = stats.frame_target_frames - target_at_downgrade;
        downgraded_scaled_delta = stats.scaled_frames - scaled_at_downgrade;

        // 3. Recovery returns to full quality and to the frame target.
        for (std::uint32_t hit = 0; hit < 30; ++hit) {
            host.host().observe_frame_time_ms(1.0);
        }
        const std::uint32_t target_at_restore = stats.frame_target_frames;
        restored_presented = pump_until_presented(host, stats.presented, label, iteration);
        restored_target_delta = stats.frame_target_frames - target_at_restore;

        fallbacks = stats.frame_target_fallbacks;
        presented = stats.presented;
        device_ready = stats.device_state == WindowDeviceState::Ready;
        stalled = stats.stalled;
    }

    bool ok = true;
    ok = expect(steady_ok, "every steady frame presented") && ok;
    ok = expect(steady_target_frames >= kSteadyFrames,
                "every steady full-quality frame went through the frame target") &&
         ok;
    ok = expect(downgraded_presented, "a frame presented after the forced downgrade") && ok;
    ok =
        expect(downgraded_scaled_delta >= 1, "the downgraded frame used the scaled resample") && ok;
    ok = expect(downgraded_target_delta == 0,
                "the downgraded frame did not also go through the frame target") &&
         ok;
    ok = expect(restored_presented, "a frame presented after the recovery") && ok;
    ok = expect(restored_target_delta >= 1, "the restored frame used the frame target again") && ok;
    ok = expect(fallbacks == 0, "the backend accepted the frame target") && ok;
    ok = expect(device_ready, "the run reports a healthy device") && ok;
    ok = expect(!stalled, "no frame failed: the run did not stall") && ok;
    const std::uint64_t messages = tessera::rendering::vulkan::validation_message_count();
    ok = expect(messages == 0, "the run produced no validation messages") && ok;
    if (!ok) {
        std::cerr << "app_window_frame_target: failed (presented=" << presented
                  << " steady=" << steady_target_frames << " validation=" << messages << ")\n";
        return 1;
    }
    std::cout << "app_window_frame_target: ok (presented=" << presented
              << " steady=" << steady_target_frames << " validation=" << messages << ")\n";
    return 0;
}
