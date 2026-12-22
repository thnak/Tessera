// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/app/frame_times.hpp"
#include "tessera/diagnostics/memory.hpp"
#include "tessera/hal/window.hpp"
#include "tessera/rendering/rhi/types.hpp"
#include "tessera/runtime/diagnostics.hpp"
#include "tessera/ui/scale/aa_policy.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace tessera::app {

// One pass of the last completed frame graph submission (ADR-146 landing 6, issue #1854). `name`
// borrows the compiled pass name and outlives the copy. CPU time is always recorded; GPU time is
// present only when the device produced a usable per-pass timestamp pair.
struct WindowFramePassTiming {
    std::string_view name;
    double cpu_ms = 0.0;
    double gpu_ms = 0.0;
    bool gpu_available = false;
};

inline constexpr std::size_t kWindowFrameMaxPassTimings = 6;

// Device health when run() returned. A caller distinguishes a clean exit (Ready, or Unavailable for
// a host that never had a presentation surface) from a run that stopped because a lost device could
// not be recovered (Lost; run() also sets WindowFrameStats::stalled).
enum class WindowDeviceState : std::uint8_t {
    Unavailable,
    Ready,
    Lost,
};

// Counters of one run() call (or the accumulation of pump_once() calls); a skipped run (no window
// backend or no presentation surface) reports available == false and zero frames.
struct WindowFrameStats {
    bool available = false;
    bool stalled = false;     // run() gave up after repeated frame failures (lost device, no image)
    std::uint32_t frames = 0; // frames painted and submitted
    std::uint32_t presented = 0;
    // OS-compositor layers (ADR-146 section 4, landing 5 follow-up): how many dirty layers
    // presented over the run, and how many frames presented only layers. A layer-only frame
    // acquires, paints and presents no UI target, so it moves neither `frames` nor `presented`; its
    // shape is recorded in `frame_graph_configuration` as `kFrameConfigurationLayerOnly`.
    std::uint32_t layer_presents = 0;
    std::uint32_t layer_only_frames = 0;
    // Presented frames whose damage plan covered the whole target. The window path paints the whole
    // scene on every present, so this is the plan's verdict: a resume after a pause repaints fully.
    std::uint32_t full_repaints = 0;
    // Paint pass of the last painted frame (`runtime.cullDraws`): nodes painted, subtrees skipped.
    // Both are 0 in a frame whose view transition hides the window: the UI is not painted then.
    std::uint32_t painted_nodes = 0;
    std::uint32_t culled_subtrees = 0;
    // Vector (SVG) draws painted, and how the shared vector stack rasterized them: misses queued on
    // the GPU rasterizer, and GPU requests that fell back to ThorVG (ADR-071); group totals.
    std::uint64_t vector_draws = 0;
    std::uint64_t path_draws = 0; // foreign path draws (issue #1723)
    std::uint64_t vector_gpu_rasterizations = 0;
    std::uint64_t vector_gpu_fallbacks = 0;
    std::uint32_t idle_waits = 0;
    std::uint32_t input_events = 0;
    // Memory at the end of the run: the process's resident set (0 and invalid where the OS gives no
    // answer) and the device allocator's bytes by purpose (all zero where untracked);
    // `diagnostics::format_memory_report` renders both. `blocks` far above `allocations` is memory
    // a driver pinned for nothing; it is how the 68 MB-for-6 MB block default was found.
    diagnostics::ProcessMemory process_memory;
    diagnostics::GpuMemory gpu_memory;
    // The offscreen pool (offscreen-layers.md 5e): targets and bytes held now, the peak live
    // together in any frame, and the requests a cap refused over the run (each painted without its
    // effect).
    std::uint32_t offscreen_peak_live = 0;
    std::uint64_t offscreen_bytes = 0;
    std::uint64_t offscreen_refused = 0;
    // OS memory-pressure hints the window has answered by releasing its rebuildable memory.
    std::uint32_t memory_pressure_trims = 0;
    // Caret visibility flips produced by a blink tick (two per visible+hidden period). A flip
    // requests exactly one frame, so this also counts the caret's frames.
    std::uint32_t caret_blinks = 0;
    // Loop iterations that parked because the window was occluded/minimized. They acquire, paint
    // and present nothing and are not counted as idle_waits (different reason, same no-work rule).
    std::uint32_t paused_iterations = 0;
    // Bounded device-loss recovery (docs/design/window-resize.md section 7): successful recoveries
    // in this run, attempts charged against the budget (app/recovery_policy.hpp), and the final
    // health.
    std::uint32_t recovered = 0;
    std::uint32_t recovery_attempts = 0;
    WindowDeviceState device_state = WindowDeviceState::Unavailable;
    // Swapchain frame pacing (docs/design/gpu/frames.md section 5.1), sampled once per frame
    // attempt from a host counter query: the completion value the GPU reached, how many frame slots
    // are still in flight (0..2), and how many acquires skipped the tick because no slot was
    // reusable. All zero on backends without timeline pacing.
    std::uint64_t timeline_value = 0;
    std::uint32_t frames_in_flight = 0;
    std::uint32_t slots_skipped = 0;
    // Adaptive render scale (docs/design/performance.md section 6.1): the controller's multiplier
    // in force for the last frame, the extent the scene actually rendered into, and the swapchain
    // extent it was presented at. At the default `renderScale` of 1.0 the two extents are equal,
    // `scaled_frames` stays 0 and the frame is the unchanged full-quality direct path.
    float render_scale = 1.0f;
    rendering::rhi::Extent2D target_extent{};
    rendering::rhi::Extent2D present_extent{};
    // Frames presented through a resample of the smaller target (a downgrade was in force), and
    // frames that stayed at full quality because the backend refused the extra target.
    std::uint32_t scaled_frames = 0;
    std::uint32_t scale_fallbacks = 0;
    // ADR-083 frame target (`runtime.frameTarget`): frames painted into the window's persistent
    // target and copied into the swapchain image, and frames that painted directly instead because
    // the target could not be allocated.
    std::uint32_t frame_target_frames = 0;
    std::uint32_t frame_target_fallbacks = 0;
    // Of `frame_target_frames`, those that replayed only the damage plan's regions over the
    // previous frame (LoadOp::Load) instead of redrawing the whole target (ADR-083 follow-up 2).
    std::uint32_t frame_target_partial_frames = 0;
    // ADR-083 follow-up 3. Of `frame_target_frames`, those whose composite copied only the regions
    // the acquired image missed, and those that carried a retention canary probe. The verdict of
    // the canary: 0 not verified yet (whole-target copies), 1 verified (damage-only copies), 2
    // failed (whole-target copies for good).
    std::uint32_t frame_target_damage_copies = 0;
    std::uint32_t frame_target_canary_probes = 0;
    std::uint8_t frame_target_retention = 0;
    // Adaptive present cap (docs/design/performance.md section 6, step 3): the cap the pacer is
    // currently applying (0 = uncapped), the present interval that cap derives (0 = present when
    // ready), and how many times a quality change moved the cap. The cap is applied through the
    // pacer's existing rate-change path, so a downgrade takes effect at the next frame boundary
    // without a blocking wait or a swapchain recreation.
    double present_cap_hz = 0.0;
    double present_interval_seconds = 0.0;
    std::uint32_t present_cap_changes = 0;
    // GPU frame-time signal (docs/design/performance.md section 6.1): which source produced the
    // last adaptive-quality observation, how many observations used a completed submission's GPU
    // interval, and how many fell back to the CPU time even though the device reported usable
    // timestamps (the first frame after startup, a skipped read, a missing interval). A fallback is
    // counted, never reported as a GPU number.
    runtime::FrameTimeSource frame_time_source = runtime::FrameTimeSource::Cpu;
    std::uint32_t gpu_frame_time_samples = 0;
    // The latest GPU timestamp interval read back (ms; at most two frames old, 0 before the first),
    // for measurement tools that want the per-frame series rather than the adaptive signal.
    double last_gpu_frame_time_ms = 0.0;
    std::uint32_t gpu_frame_time_fallbacks = 0;
    // Frame graph (ADR-146 landing 6, issue #1854): the selected configuration bits, live vs
    // culled passes, derived transitions and transient reuse of the last frame; cumulative plan
    // cache and per-pass timestamp counters; hook presence; and the last completed submission's
    // per-pass CPU/GPU timings. A layer-only frame records `kFrameConfigurationLayerOnly` here with
    // zero passes. All zero until a frame records: a driver that never paints keeps the zero
    // accounting.
    std::uint32_t frame_graph_configuration = 0;
    std::uint32_t frame_graph_passes = 0;
    std::uint32_t frame_graph_culled = 0;
    std::uint32_t frame_graph_transitions = 0;
    std::uint32_t frame_graph_transition_batches = 0;
    std::uint32_t frame_graph_transients_created = 0;
    std::uint32_t frame_graph_transients_reused = 0;
    std::uint32_t frame_graph_transients_aliased = 0;
    std::uint64_t frame_graph_cache_hits = 0;
    std::uint64_t frame_graph_cache_misses = 0;
    bool underlay_hook = false;
    bool overlay_hook = false;
    std::uint64_t frame_graph_gpu_pass_samples = 0;
    std::uint64_t frame_graph_gpu_pass_unavailable = 0;
    std::array<WindowFramePassTiming, kWindowFrameMaxPassTimings> frame_graph_pass_timings{};
    std::uint32_t frame_graph_pass_timing_count = 0;
    // The resolved OS backdrop of the window and whether it presents a translucent client area
    // (docs/specs/glass-v1.md section 6). They are read from the platform's WindowMetrics when the
    // run starts, and the opaque fallback reports the first two as `NoMaterial`/false.
    hal::BackdropMaterial backdrop = hal::BackdropMaterial::NoMaterial;
    bool transparent = false;
    // Display capabilities (docs/specs/os-events-v1.md sections 2 and 11, ADR-023 rule 4): how many
    // times a `RefreshRateChanged`/topology event moved the pacer's divisor base away from its
    // creation-time value (0 for a static window), and the topology list length read at the last
    // display event (0 when the backend has no per-monitor source). The display id and refresh are
    // already observable through `WindowMetrics`, so they are not duplicated here.
    std::uint32_t refresh_rate_changes = 0;
    std::uint8_t display_count = 0;
    // Display-aware AA (docs/design/display-aware-rendering.md section 6): the device scale the
    // last frame was painted at and the policy resolved from the window's latest metrics. Both are
    // resolved between frames - at creation and on a metrics change - so a frame never moves them;
    // they are reported here so a test can prove the window wired the policy rather than leaving
    // the renderer on its golden default.
    float device_scale = 1.0f;
    ui::scale::AaPolicy aa_policy = ui::scale::golden_aa_policy();
    // The frame's composed CSS -> target factor (device scale x adaptive render-scale factor),
    // which the window hands to the batched renderer so the CSS-painted scene and the T1 glyph
    // quads land on the physical pixel grid. 1.0/1.0 is the path where the transform is not applied
    // at all.
    float content_scale_x = 1.0f;
    float content_scale_y = 1.0f;
    // MSAA sample count of the presentation stack (1 or 4; display-aware-rendering.md section 4,
    // S8), resolved once per presentation generation.
    std::uint32_t sample_count = 1;
    // Present intervals of run() with the first warmup drop (kBenchWarmupFrames); bench_report.hpp.
    FrameTimeSummary frame_times;
};

} // namespace tessera::app
