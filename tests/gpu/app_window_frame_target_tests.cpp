// SPDX-License-Identifier: MIT
//
// The ADR-083 persistent frame target on the real window path (`runtime.frameTarget`, follow-up 1).
// A hidden window plus a Vulkan swapchain is driven through WindowHost::pump_once():
//
//  1. with the switch on, a full-quality frame paints into the window's frame target and the same
//     submission copies it into the acquired image (RHI 1.25 copy into a swapchain image);
//  2. a forced adaptive render-scale downgrade still presents through its own resample, not the
//     frame target (the offscreen paths are folded in by a later slice);
//  3. after recovery the frames go through the frame target again;
//  4. small label changes replay only their damage regions over the previous frame (follow-up 2),
//     and the target they leave is byte-identical to a full redraw of the same scene (the
//     dirty == full contract of damage_equivalence_tests, on the window path);
//  5. the retention canary reaches a verdict, and once it is verified the composites copy only the
//     regions each swapchain image misses (follow-up 3); its audit probes, which compare tiles
//     outside every listed region, keep passing;
//  6. in the hybrid mode a full repaint paints directly into the image (no frame target), the next
//     partial plan redraws the target in full, and the frames after it are partial again.
//
// The run stays validation-clean with synchronization validation on, which is what proves the one
// shared target needs no per-slot copy: frame N+1's clear waits on frame N's copy read through the
// backend's barrier. Skips without a window backend, the validation layer, or a swapchain whose
// images accept a copy (`Swapchain::supports_copy_present()`).

#include "tessera/app/window.hpp"
#include "tessera/rendering/vulkan/vulkan_validation.hpp"
#include "tessera/runtime/config.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <utility>

#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif

namespace {

using tessera::FrameTargetMode;
using tessera::app::WindowDeviceState;
using tessera::app::WindowFrameStats;
using tessera::app::WindowHost;
using tessera::ui::Node;
using tessera::ui::PaintData;
using tessera::ui::style::compile_stylesheet;

constexpr std::uint32_t kMaxIterations = 300;
constexpr std::uint32_t kSteadyFrames = 6;
// The oversized swapchain floor (vulkan_present_scaling.hpp): images at least this wide under a
// 320 px window mean the driver took that path, where adaptive render scale does not apply.
constexpr std::uint32_t kOversizedFloorWidth = 1920;
// Only the samples a test injects may move adaptive quality: real frames are slow on a loaded
// machine, so the budget is set where no wall-clock frame can miss it.
constexpr double kInjectedBudgetMs = 1e9;
constexpr double kInjectedMissMs = 2e9;
// Enough composites for every swapchain image to be probed once, then one audit interval more.
constexpr std::uint32_t kCanaryFrames = 160;
constexpr std::uint8_t kRetentionVerified = 1;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_window_frame_target: " << message << "\n";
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

// Pumps without touching the scene, for a frame driven only by a requested full repaint.
bool pump_unchanged_until_presented(WindowHost& host, std::uint32_t presented_before) {
    for (std::uint32_t attempt = 0; attempt < kMaxIterations; ++attempt) {
        (void)host.pump_once();
        if (host.stats().presented > presented_before) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}

// Hybrid mode (follow-up 3): full redraws skip the frame target, partial plans use it.
bool run_hybrid(Node& root, Node& label, const tessera::app::WindowOptions& base) {
    tessera::app::WindowOptions options = base;
    options.title = "Tessera frame target (hybrid)";
    options.runtime.frame_target = FrameTargetMode::Hybrid;
    WindowHost host(root, compile_stylesheet("Text { font-size: 16px; }"), options);
    if (!host.available()) {
        return true;
    }
    const WindowFrameStats& stats = host.stats();
    std::uint32_t iteration = 100;
    bool presented = true;
    for (std::uint32_t frame = 0; frame < kSteadyFrames; ++frame) {
        presented = pump_until_presented(host, stats.presented, label, iteration) && presented;
    }
    if (stats.frame_target_frames == 0 && stats.frame_target_fallbacks == 0) {
        return true; // the swapchain images accept no copy: nothing to check
    }
    // A requested full repaint paints straight into the image; the next partial plan redraws the
    // stale target in full, and the one after it is partial. A frame attempt that finds its slot
    // busy carries its plan into the retry (ADR-083 follow-up 10), so the sequence holds even on a
    // GPU that presents across adapters.
    const std::uint32_t target_before_full = stats.frame_target_frames;
    host.host().request_full_repaint();
    presented = pump_unchanged_until_presented(host, stats.presented) && presented;
    const std::uint32_t full_target_delta = stats.frame_target_frames - target_before_full;
    const std::uint32_t target_before_seed = stats.frame_target_frames;
    const std::uint32_t partial_before_seed = stats.frame_target_partial_frames;
    presented = pump_until_presented(host, stats.presented, label, iteration) && presented;
    const std::uint32_t seed_target_delta = stats.frame_target_frames - target_before_seed;
    const std::uint32_t seed_partial_delta =
        stats.frame_target_partial_frames - partial_before_seed;
    const std::uint32_t partial_before = stats.frame_target_partial_frames;
    presented = pump_until_presented(host, stats.presented, label, iteration) && presented;
    const std::uint32_t partial_delta = stats.frame_target_partial_frames - partial_before;

    bool ok = true;
    ok = expect(presented, "hybrid: every frame presented") && ok;
    ok = expect(full_target_delta == 0, "hybrid: a full repaint painted directly") && ok;
    ok = expect(seed_target_delta == 1 && seed_partial_delta == 0,
                "hybrid: the frame after a direct one redrew the target in full") &&
         ok;
    ok = expect(partial_delta == 1, "hybrid: the next frame replayed only its damage") && ok;
    ok = expect(!stats.stalled && stats.device_state == WindowDeviceState::Ready,
                "hybrid: the run stayed healthy") &&
         ok;
    if (ok) {
        tessera::testing::out() << "app_window_frame_target: hybrid ok (frames=" << stats.frames
                                << " through_target=" << stats.frame_target_frames
                                << " partial=" << stats.frame_target_partial_frames << ")\n";
    }
    return ok;
}

// A lowered render scale must not take a partial plan off the frame target (issue #1457): a scaled
// frame bypasses the target and leaves it stale, so the frame after it would repaint in full and
// keep the controller down. Partial plans keep replaying only their damage at the lowered scale.
bool run_scaled_partial(Node& root, Node& label, const tessera::app::WindowOptions& base) {
    tessera::app::WindowOptions options = base;
    options.title = "Tessera frame target (lowered scale)";
    options.runtime.frame_target = FrameTargetMode::Hybrid;
    options.runtime.frame_budget_ms = kInjectedBudgetMs;
    options.runtime.render_scale = 1.0f;
    options.runtime.min_render_scale = 0.5f;
    WindowHost host(root, compile_stylesheet("Text { font-size: 16px; }"), options);
    if (!host.available()) {
        return true;
    }
    const WindowFrameStats& stats = host.stats();
    std::uint32_t iteration = 200;
    bool presented = true;
    for (std::uint32_t frame = 0; frame < kSteadyFrames; ++frame) {
        presented = pump_until_presented(host, stats.presented, label, iteration) && presented;
    }
    if (stats.frame_target_frames == 0 && stats.frame_target_fallbacks == 0) {
        return true; // the swapchain images accept no copy: nothing to check
    }
    for (std::uint32_t hit = 0; hit < 40; ++hit) {
        host.host().observe_frame_time_ms(1.0);
    }
    for (std::uint32_t miss = 0; miss < 4; ++miss) {
        host.host().observe_frame_time_ms(kInjectedMissMs); // one ladder step down
    }
    const std::uint32_t scaled_before = stats.scaled_frames;
    const std::uint32_t partial_before = stats.frame_target_partial_frames;
    // The scale change itself asks for one full repaint, which is scaled and leaves the target
    // stale; the frame after it refills the target at full quality and the rest are partial.
    constexpr std::uint32_t kLoweredFrames = 8;
    for (std::uint32_t frame = 0; frame < kLoweredFrames; ++frame) {
        presented = pump_until_presented(host, stats.presented, label, iteration) && presented;
    }
    bool ok = true;
    ok = expect(presented, "lowered scale: every frame presented") && ok;
    ok = expect(stats.render_scale < 1.0f, "lowered scale: the controller is below full quality") &&
         ok;
    ok = expect(stats.scaled_frames - scaled_before <= 1,
                "lowered scale: only the scale change's full repaint was scaled") &&
         ok;
    ok = expect(stats.frame_target_partial_frames - partial_before >= kLoweredFrames - 3,
                "lowered scale: partial plans kept replaying only their damage") &&
         ok;
    if (!ok) {
        tessera::testing::err() << "app_window_frame_target: lowered scale: scaled="
                                << stats.scaled_frames - scaled_before
                                << " partial=" << stats.frame_target_partial_frames - partial_before
                                << "\n";
    }
    return ok;
}

} // namespace

int main() {
    Node root(1);
    Node& label = root.add_child(std::make_unique<Node>(2));
    label.set_element_kind("Text");
    set_label(label, 0);
    // A rounded box pulled up over the label row: every label damage region cuts through its
    // rounded top corners, the case a clipped replay must not flatten into a plain rect.
    Node& box = root.add_child(std::make_unique<Node>(3));
    box.set_element_kind("View");
    box.set_class_name("box");

    tessera::app::WindowOptions options;
    options.title = "Tessera frame target";
    options.width = 320;
    options.height = 200;
    options.visible = false;
    options.font_path = TESSERA_TEST_FONT;
    options.blocking_font_load = true;
    options.validation = true;
    options.runtime.frame_target = FrameTargetMode::Always;
    options.runtime.frame_budget_ms = kInjectedBudgetMs;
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
    std::uint32_t partial_delta = 0;
    bool full_presented = false;
    bool captured = false;
    std::size_t differing_bytes = 0;
    std::uint32_t diff_min_x = ~0U;
    std::uint32_t diff_min_y = ~0U;
    std::uint32_t diff_max_x = 0;
    std::uint32_t diff_max_y = 0;
    std::uint32_t target_width = 0;
    std::uint32_t target_height = 0;
    std::uint8_t retention = 0;
    bool oversized = false;
    std::uint32_t damage_copies = 0;
    std::uint32_t probes_after_verdict = 0;
    {
        WindowHost host(
            root,
            compile_stylesheet(
                "Text { font-size: 16px; } .box { margin-top: -10px; margin-left: 40px; "
                "width: 120px; height: 50px; border-radius: 12px; "
                "background-color: #3060c0; }"),
            options);
        if (!host.available()) {
            tessera::testing::out()
                << "app_window_frame_target: skipped (no window backend or presentation "
                   "surface)\n";
            return 0;
        }
        if (!tessera::rendering::vulkan::validation_active()) {
            tessera::testing::out()
                << "app_window_frame_target: skipped (validation layer unavailable)\n";
            return 0;
        }
        std::uint32_t iteration = 0;
        const WindowFrameStats& stats = host.stats();
        (void)pump_until_presented(host, 0, label, iteration);
        if (stats.frame_target_frames == 0 && stats.frame_target_fallbacks == 0) {
            tessera::testing::out()
                << "app_window_frame_target: skipped (the swapchain images accept no copy)\n";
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
        // Frame-graph diagnostics (ADR-146 landing 6): a completed submission publishes one timing
        // entry per live pass, and every pass either produced a GPU interval or counted an
        // unavailable sample. The frame content above is unchanged, which the readbacks below
        // prove.
        steady_ok = expect(stats.frame_graph_passes > 0 &&
                               stats.frame_graph_pass_timing_count == stats.frame_graph_passes,
                           "the window publishes one timing per live graph pass") &&
                    steady_ok;
        steady_ok =
            expect(stats.frame_graph_gpu_pass_samples + stats.frame_graph_gpu_pass_unavailable > 0,
                   "the window accounts per-pass timestamp samples") &&
            steady_ok;
        bool named = false;
        for (std::uint32_t i = 0; i < stats.frame_graph_pass_timing_count; ++i) {
            named = named || !stats.frame_graph_pass_timings[i].name.empty();
        }
        steady_ok = expect(named, "the timing entries carry the compiled pass names") && steady_ok;

        // 2. A forced downgrade presents through the scaled resample, not the frame target.
        for (std::uint32_t miss = 0; miss < 4; ++miss) {
            host.host().observe_frame_time_ms(kInjectedMissMs);
        }
        const std::uint32_t target_at_downgrade = stats.frame_target_frames;
        const std::uint32_t scaled_at_downgrade = stats.scaled_frames;
        downgraded_presented = pump_until_presented(host, stats.presented, label, iteration);
        downgraded_target_delta = stats.frame_target_frames - target_at_downgrade;
        downgraded_scaled_delta = stats.scaled_frames - scaled_at_downgrade;
        oversized = stats.present_extent.width >= kOversizedFloorWidth;

        // 3. Recovery returns to full quality and to the frame target.
        for (std::uint32_t hit = 0; hit < 30; ++hit) {
            host.host().observe_frame_time_ms(1.0);
        }
        const std::uint32_t target_at_restore = stats.frame_target_frames;
        restored_presented = pump_until_presented(host, stats.presented, label, iteration);
        restored_target_delta = stats.frame_target_frames - target_at_restore;

        // 4. Partial frames, then the same scene redrawn in full: the targets must match exactly.
        const std::uint32_t partial_before = stats.frame_target_partial_frames;
        for (std::uint32_t frame = 0; frame < kSteadyFrames; ++frame) {
            steady_ok = pump_until_presented(host, stats.presented, label, iteration) && steady_ok;
        }
        partial_delta = stats.frame_target_partial_frames - partial_before;
        const auto after_partial = host.capture_frame_target();
        host.host().request_full_repaint();
        full_presented = pump_unchanged_until_presented(host, stats.presented);
        const auto after_full = host.capture_frame_target();
        captured = after_partial.has_value() && after_full.has_value() &&
                   after_partial->rgba.size() == after_full->rgba.size();
        if (captured) {
            for (std::size_t byte = 0; byte < after_full->rgba.size(); ++byte) {
                if (after_partial->rgba[byte] != after_full->rgba[byte]) {
                    ++differing_bytes;
                    const std::uint32_t pixel = static_cast<std::uint32_t>(byte / 4U);
                    const std::uint32_t x = pixel % after_full->width;
                    const std::uint32_t y = pixel / after_full->width;
                    diff_min_x = std::min(diff_min_x, x);
                    diff_min_y = std::min(diff_min_y, y);
                    diff_max_x = std::max(diff_max_x, x);
                    diff_max_y = std::max(diff_max_y, y);
                }
            }
            target_width = after_full->width;
            target_height = after_full->height;
        }

        // 5. The canary reaches a verdict; verified, the composites copy only the damage, and its
        //    audit probes keep passing.
        std::uint32_t probes_at_verdict = 0;
        bool verdict_seen = false;
        for (std::uint32_t frame = 0; frame < kCanaryFrames; ++frame) {
            steady_ok = pump_until_presented(host, stats.presented, label, iteration) && steady_ok;
            if (!verdict_seen && stats.frame_target_retention != 0) {
                verdict_seen = true;
                probes_at_verdict = stats.frame_target_canary_probes;
            }
        }
        retention = stats.frame_target_retention;
        damage_copies = stats.frame_target_damage_copies;
        probes_after_verdict = stats.frame_target_canary_probes - probes_at_verdict;

        fallbacks = stats.frame_target_fallbacks;
        presented = stats.presented;
        device_ready = stats.device_state == WindowDeviceState::Ready;
        stalled = stats.stalled;
    }

    bool ok = true;
    ok = expect(retention != 0, "the retention canary reached a verdict") && ok;
    if (retention == kRetentionVerified) {
        ok = expect(damage_copies > 0, "verified retention: composites copied only the damage") &&
             ok;
        ok = expect(probes_after_verdict > 0, "verified retention: the canary kept auditing") && ok;
    }
    ok = run_hybrid(root, label, options) && ok;
    ok = run_scaled_partial(root, label, options) && ok;
    ok = expect(steady_ok, "every steady frame presented") && ok;
    ok = expect(steady_target_frames >= kSteadyFrames,
                "every steady full-quality frame went through the frame target") &&
         ok;
    ok = expect(downgraded_presented, "a frame presented after the forced downgrade") && ok;
    if (oversized) {
        // Oversized swapchain images (Windows) take no adaptive render scale.
        ok = expect(downgraded_scaled_delta == 0, "an oversized swapchain never resamples") && ok;
    } else {
        ok =
            expect(downgraded_scaled_delta >= 1, "the downgraded frame used the scaled resample") &&
            ok;
        ok = expect(downgraded_target_delta == 0,
                    "the downgraded frame did not also go through the frame target") &&
             ok;
    }
    ok = expect(restored_presented, "a frame presented after the recovery") && ok;
    ok = expect(restored_target_delta >= 1, "the restored frame used the frame target again") && ok;
    ok = expect(fallbacks == 0, "the backend accepted the frame target") && ok;
    ok = expect(partial_delta >= kSteadyFrames - 1,
                "the label changes replayed only their damage over the previous frame") &&
         ok;
    ok = expect(full_presented, "the requested full repaint presented") && ok;
    ok = expect(captured, "both frame targets were read back at the same size") && ok;
    ok =
        expect(differing_bytes == 0, "partial frames leave the same pixels as a full redraw") && ok;
    ok = expect(device_ready, "the run reports a healthy device") && ok;
    ok = expect(!stalled, "no frame failed: the run did not stall") && ok;
    const std::uint64_t messages = tessera::rendering::vulkan::validation_message_count();
    ok = expect(messages == 0, "the run produced no validation messages") && ok;
    if (!ok) {
        tessera::testing::err() << "app_window_frame_target: failed (presented=" << presented
                                << " steady=" << steady_target_frames
                                << " partial=" << partial_delta
                                << " differing_bytes=" << differing_bytes << " in x " << diff_min_x
                                << ".." << diff_max_x << " y " << diff_min_y << ".." << diff_max_y
                                << " of " << target_width << "x" << target_height
                                << " retention=" << int{retention}
                                << " damage_copies=" << damage_copies << " validation=" << messages
                                << ")\n";
        return 1;
    }
    tessera::testing::out() << "app_window_frame_target: ok (presented=" << presented
                            << " steady=" << steady_target_frames << " partial=" << partial_delta
                            << " retention=" << int{retention} << " damage_copies=" << damage_copies
                            << " audits=" << probes_after_verdict << " validation=" << messages
                            << ")\n";
    return 0;
}
