// SPDX-License-Identifier: MIT
//
// The window driver's frame path (issue #228): one frame attempt - acquire, paint, present - and
// the swapchain frame-pacing sample that follows it. Split out of `window.cpp` when the
// multi-window refactor pushed that file past its size budget; the boundary is the one the code
// already had, since `render_and_present` is the only function that touches the acquired image.
//
// The shared caches this path draws through (the renderer, the text stack, the sink, the pipelines)
// belong to the `WindowDevice` group, not to this window: they are reached through the
// `renderer()`, `text()`, `sink()` and `present_pipeline()` accessors so a device generation change
// cannot leave a stale pointer here. The swapchain, the scaled targets and the in-flight command
// lists are this window's own.

#include "health_report.hpp"
#include "layer_frame_policy.hpp"
#include "tessera/app/frame_guard.hpp"
#include "tessera/app/idle_policy.hpp"
#include "tessera/app/recovery_policy.hpp"
#include "tessera/diagnostics/trace.hpp"
#include "tessera/hal/timer/steady_time.hpp"
#include "tessera/rendering/rhi/swapchain.hpp"
#include "tessera/runtime/frame_time_source.hpp"
#include "tessera/ui/paint/clipped_paint_sink.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scale/render_target_extent.hpp"
#include "window_frame_graph.hpp"
#include "window_image.hpp"
#include "window_impl.hpp"
#include "window_vector.hpp"
#include "window_view_transition.hpp"

#include <cstdint>
#include <cstdio>
#include <optional>

namespace tessera::app {

namespace hal = tessera::hal;
namespace rhi = tessera::rendering::rhi;

// One rendered frame: reuse a free slot, acquire, paint the whole scene, submit async and present.
// `full_repaint` is the plan's verdict from the host frame; it is recorded so a caller can prove a
// resume repainted the whole target.
WindowHost::Impl::FrameResult WindowHost::Impl::render_and_present(bool full_repaint) {
    if (device == nullptr || swapchain == nullptr) {
        return FrameResult::Skipped;
    }
    sample_frame_sync();
    // A slot whose GPU work is still running is skipped, never waited on: the UI thread must not
    // block on the GPU (ADR-021). The frame is retried on the next tick. This is backpressure, not
    // a failure: under load a busy slot can stay busy for longer than a frame, so it reports Busy
    // and leaves the failure budget alone.
    if (in_flight[slot] && !in_flight[slot]->is_complete()) {
        // A lost device never completes it either; report the loss instead of skipping forever.
        return device->status() == rhi::DeviceStatus::Lost ? FrameResult::DeviceLost
                                                           : FrameResult::Busy;
    }
    // The slot's GPU work has completed (a non-blocking is_complete() poll above), so its recorded
    // timestamp pair can be read without waiting (ADR-021). The interval is consumed at this
    // frame's observation and is at most two frames old: a value is only readable after its
    // submission completed, which is what keeps the read a host query instead of a wait.
    if (in_flight[slot]) {
        double gpu_frame_time_ms = 0.0;
        if (in_flight[slot]->gpu_frame_time_ms(gpu_frame_time_ms)) {
            frame_time.publish(gpu_frame_time_ms);
            stats.last_gpu_frame_time_ms = gpu_frame_time_ms;
            if (options.trace != nullptr && gpu_frame_time_ms > 0.0) {
                options.trace->complete(
                    "gpu.frame", diagnostics::TraceCategory::Gpu,
                    static_cast<std::uint64_t>(gpu_frame_time_ms * 1000.0 + 0.5),
                    diagnostics::TraceTrack::Gpu, stats.frames + 1, 0);
            }
        }
        // Per-pass GPU intervals are readable now for the same reason: the slot completed, so this
        // is a host query of finished timestamp pairs, never a wait (ADR-021).
        frame_graph.read_completed_pass_timings(slot, *in_flight[slot], options.trace);
        const auto& completed = frame_graph.completed_pass_timings();
        stats.frame_graph_pass_timing_count = completed.count < kWindowFrameMaxPassTimings
                                                  ? completed.count
                                                  : kWindowFrameMaxPassTimings;
        for (std::uint32_t i = 0; i < stats.frame_graph_pass_timing_count; ++i) {
            const auto& source = completed.timings[i];
            WindowFramePassTiming& target = stats.frame_graph_pass_timings[i];
            target.name = source.name;
            target.cpu_ms = source.cpu_ms;
            target.gpu_ms = source.gpu_ms;
            target.gpu_available = source.gpu_available;
        }
        stats.frame_graph_gpu_pass_samples = frame_graph.diagnostics().counters().gpu_pass_samples;
        stats.frame_graph_gpu_pass_unavailable =
            frame_graph.diagnostics().counters().gpu_pass_unavailable;
        in_flight[slot].reset();
        frame_target.frame_completed(slot); // its retention probe, if any, is readable now
    }

    // Adaptive render scale (docs/design/performance.md section 6, step 2): the scene may render
    // into a target of the presented pixel grid times the controller's renderScale, and the frame
    // is presented through it. The multiplier is read from the decision in force, so a change lands
    // at this frame boundary. At scale 1.0 the extents are equal and the frame takes the direct
    // path, byte for byte the full-quality frame. The offscreen choice itself (adaptive scale,
    // glass, 4x MSAA) is prepare_frame_graph's, resolved before the image is acquired: a 4x
    // presentation whose offscreen target cannot be allocated skips the attempt without leaving an
    // acquired image unpresented.
    rhi::Extent2D presented = swapchain->extent();
    ui::scale::AdaptiveTargetExtent adaptive =
        ui::scale::adaptive_target_extent(presented, host->adaptive_quality().render_scale);
    // An oversized swapchain's images are larger than the window and shown 1:1 from its top-left
    // corner: the scene is the window-sized region of the image, at content scale 1 (the adaptive
    // render scale does not apply, its resample would stretch the whole image).
    rhi::Extent2D scene_extent = presented;
    if (swapchain->supports_oversized_present()) {
        const hal::WindowMetrics now_metrics = window->metrics();
        if (now_metrics.physical_width > 0 && now_metrics.physical_height > 0 &&
            now_metrics.physical_width <= presented.width &&
            now_metrics.physical_height <= presented.height) {
            scene_extent = {now_metrics.physical_width, now_metrics.physical_height};
            adaptive = ui::scale::AdaptiveTargetExtent{presented, scene_extent, false, 1.0f, 1.0f};
        }
    }
    // ADR-083: whether this frame's plan can replay only its regions over the frame target. The
    // overlay panel redraws every frame, and a translucent window clears to transparent black,
    // which a blended fill cannot restore over old pixels, so both keep the full redraw. In the
    // hybrid mode only such frames go through the frame target.
    const rendering::RedrawPlan& host_plan = host->last_render().redraw_plan;
    // A composing view transition paints the new UI in full and composites the old/new root pair
    // and the shared-element groups over it. The compositor draws into a single-sample target of
    // the window size, so a multisampled or adaptively scaled frame ends the transition with the
    // `capture` skip and the new UI is painted directly with full damage.
    bool view_transition_compose = view_transition != nullptr && view_transition->composing();
    if (view_transition_compose && adaptive.scaled) {
        // Rapid retriggering makes frames slow, which lowers the render scale; ending the
        // transition for that would drop exactly the animation that caused the load. The frames
        // of a transition stay at full quality instead.
        adaptive = ui::scale::AdaptiveTargetExtent{presented, scene_extent, false, 1.0f, 1.0f};
    }
    if (view_transition_compose && presentation_sample_count_ > 1) {
        view_transition->abort_capture();
        view_transition_compose = false;
        full_repaint = true;
    }
    const auto partial_candidate = [&] {
        return !view_transition_compose && !options.runtime.diagnostics_overlay &&
               !translucent_presentation &&
               detail::FrameTarget::plan_partial(host_plan, full_repaint) &&
               frame_target.map_plan(host_plan, device_scale, presented);
    };
    bool candidate = partial_candidate();
    // A frame that replays only its damage over the frame target is already cheap, and a scaled
    // frame bypasses the target and leaves it stale, so the next frame would repaint in full:
    // slow frames would then keep the controller at the lower scale, and every later frame would
    // stay a full repaint (issue #1457). A partial plan therefore keeps the full-quality extent;
    // only a frame that really redraws everything is scaled.
    if (candidate && adaptive.scaled &&
        options.runtime.frame_target != tessera::FrameTargetMode::Off) {
        adaptive = ui::scale::AdaptiveTargetExtent{presented, scene_extent, false, 1.0f, 1.0f};
    }
    detail::FrameGraphFrameState frame_state;
    frame_state.scene_extent = scene_extent;
    if (!prepare_frame_graph(slot, presented, adaptive, candidate, view_transition_compose,
                             full_repaint, frame_state)) {
        return FrameResult::Skipped;
    }

    std::optional<std::uint32_t> image;
    for (int attempt = 0; attempt < 4 && !image; ++attempt) {
        const auto acquired = swapchain->acquire_next_image(100);
        if (acquired) {
            image = *acquired;
            break;
        }
        if (acquired.error() == rhi::SwapchainError::OutOfDate) {
            // A same-size resize is a documented no-op, so recreate at the window's real size.
            recreate_swapchain();
            // The target description, the offscreen targets and the adaptive extent were all
            // derived from the swapchain's OLD extent before this acquire. Painting with them into
            // the recreated, larger image drew only the old rectangle and left the rest cleared
            // (a maximized window showed its previous size and black beyond it). Nothing is
            // acquired yet, so re-deriving here is safe.
            presented = swapchain->extent();
            scene_extent = presented;
            adaptive =
                ui::scale::adaptive_target_extent(presented, host->adaptive_quality().render_scale);
            frame_target.reset_images(swapchain->image_count());
            if (view_transition_compose && adaptive.scaled) {
                adaptive =
                    ui::scale::AdaptiveTargetExtent{presented, scene_extent, false, 1.0f, 1.0f};
            }
            candidate = partial_candidate();
            frame_state.scene_extent = scene_extent;
            if (!prepare_frame_graph(slot, presented, adaptive, candidate, view_transition_compose,
                                     full_repaint, frame_state)) {
                return FrameResult::Skipped;
            }
            continue;
        }
        if (acquired.error() == rhi::SwapchainError::DeviceLost) {
            return FrameResult::DeviceLost;
        }
        break;
    }
    if (!image) {
        return FrameResult::Skipped;
    }
    rhi::RenderTarget* target = swapchain->image_target(*image);
    if (target == nullptr) {
        return FrameResult::Skipped;
    }
    frame_state.image_index = *image;
    frame_state.image_target = target;
    if (!frame_state.offscreen && !frame_state.composite) {
        frame_state.paint_target = target;
    }
    diagnostics::TraceSpan upload_trace(options.trace, "upload", diagnostics::TraceCategory::Rhi,
                                        stats.frames + 1, 0);
    // UI-thread record stage (issue #1855): command-list creation and command recording outside
    // the paint pass (the host's paint_scene time is the separate paint stage, so the split is
    // disjoint). The trace spans and the millisecond timer read the same steady clock as the frame
    // observation below, so the measured split matches the driver's CPU frame time.
    const double record_start_s = hal::steady_now_seconds();
    double record_mark_s = record_start_s;
    double record_accum_ms = 0.0;
    diagnostics::TraceSpan record_pre(options.trace, "record", diagnostics::TraceCategory::Rhi,
                                      stats.frames + 1, 0);
    std::optional<diagnostics::TraceSpan> record_post;
    // The host frame's offscreen captures (old/new root and group images) run before this frame's
    // list, which samples them when it composes.
    if (view_transition != nullptr) {
        view_transition->flush_captures();
    }
    auto commands = device->create_command_list();
    // Arm the GPU timestamp pair before the first command is recorded. A false return (the probe
    // says timestamps are unusable, or the backend does not implement them) costs nothing and the
    // frame keeps the CPU signal.
    (void)commands->begin_gpu_timestamps(static_cast<std::uint32_t>(slot));
    // Same slot contract for the per-pass ring: armed before the first command and read only once
    // this submission completed. An unsupported device returns false and the frame reports its
    // passes as unavailable samples while keeping the CPU timings.
    frame_graph.arm_pass_timestamps(*commands, slot);
    // ADR-083 follow-up 2: over a valid frame target a partial plan replays only its regions on
    // top of the previous frame (LoadOp::Load). The graph executes the paint/compose callbacks and
    // emits the paint->compose transition derived by the compiler.
    frame_state.commands = commands.get();
    frame_state.partial = !frame_state.view_transition_compose && frame_state.composite &&
                          candidate && frame_target.content_valid();
    // The underlay/overlay passes (ADR-146 landing 4, issue #1850) draw into the same target the UI
    // pass paints into and see the same damage: a partial frame hands them the device-pixel regions
    // it replays, so a layer clears or redraws only those (an empty span means the whole target).
    const std::span<const rhi::Scissor> layer_damage =
        frame_state.partial ? std::span<const rhi::Scissor>{frame_target.device_plan().scissors}
                            : std::span<const rhi::Scissor>{};
    for (detail::FrameLayerPassState* layer :
         {&frame_state.underlay_pass, &frame_state.overlay_pass}) {
        layer->target = frame_state.paint_target;
        layer->presented = presented;
        layer->partial = frame_state.partial;
        layer->damage = layer_damage;
    }
    frame_state.record_mark_s = record_mark_s;
    frame_state.record_accum_ms = record_accum_ms;
    frame_state.record_pre = &record_pre;
    frame_state.record_post = &record_post;
    if (!frame_graph.record(*commands, frame_state, options.trace, stats.frames + 1)) {
        return FrameResult::Skipped;
    }
    // The graph's last-frame sample is what this submission selected and recorded (the plan cache
    // hit/miss ran in prepare_frame_graph); the counters are cumulative. The layer-only path copies
    // the same sample through the same helper, so a reader sees one frame shape either way.
    detail::copy_frame_graph_sample(frame_graph.diagnostics(), stats);
    record_mark_s = frame_state.record_mark_s;
    record_accum_ms = frame_state.record_accum_ms;
    if (!frame_state.composite) {
        frame_target.note_direct(*image);
    }
    if (frame_state.composite) {
        ++stats.frame_target_frames;
        stats.frame_target_partial_frames += frame_state.partial ? 1U : 0U;
        stats.frame_target_damage_copies += frame_state.composite_damage_only ? 1U : 0U;
        stats.frame_target_canary_probes += frame_state.composite_probed ? 1U : 0U;
    }
    stats.frame_target_retention = static_cast<std::uint8_t>(frame_target.canary().verdict());
    stats.render_scale = host->adaptive_quality().render_scale;
    stats.present_extent = presented;
    stats.target_extent = frame_state.paint_target->extent();
    stats.device_scale = device_scale;
    stats.aa_policy = aa_policy;
    stats.sample_count = presentation_sample_count_;
    if (frame_state.scaled) {
        ++stats.scaled_frames;
    }
    record_pre.end();
    if (record_post) {
        record_post->end();
    }
    const double submit_start_s = hal::steady_now_seconds();
    record_accum_ms += (submit_start_s - record_mark_s) * 1000.0;
    const double record_ms = record_accum_ms;
    double submit_ms = 0.0;
    {
        diagnostics::TraceSpan submit_trace(options.trace, "submit",
                                            diagnostics::TraceCategory::Rhi, stats.frames + 1, 0);
        commands->submit_async();
        submit_ms = (hal::steady_now_seconds() - submit_start_s) * 1000.0;
    }
    in_flight[slot] = std::move(commands);
    upload_trace.end();
    host->observe_render_stages(record_ms, submit_ms);
    slot = (slot + 1) % detail::kFramesInFlight;
    ++stats.frames;
    if (detail::VectorStack* const vectors = vector(); vectors != nullptr) {
        // `slot` now names the older frame; a texture evicted during this frame is only destroyed
        // once that frame finished, because it may still sample it.
        vectors->end_frame(!in_flight[slot] || in_flight[slot]->is_complete());
        const auto cache = vectors->stats();
        stats.vector_gpu_rasterizations = cache.gpu_rasterizations;
        stats.vector_gpu_fallbacks = cache.gpu_fallbacks;
    }
    if (detail::ImageStack* const images = group->image(); images != nullptr) {
        // The texture cache is shared by the group, so the other windows' frames count too.
        bool older_done = !in_flight[slot] || in_flight[slot]->is_complete();
        for (const WindowHost* const other : group->windows()) {
            if (other->impl_.get() != this) {
                for (const auto& frame : other->impl_->in_flight) {
                    older_done = older_done && (frame == nullptr || frame->is_complete());
                }
            }
        }
        if (older_done) {
            images->advance_frame();
        }
    }
    stats.vector_draws = sink()->vector_stats().draws;
    stats.path_draws = sink()->path_stats().draws;

    diagnostics::TraceSpan present_trace(options.trace, "present", diagnostics::TraceCategory::Rhi,
                                         stats.frames, 0);
    const auto present = swapchain->present(*image);
    if (present || present.error() == rhi::SwapchainError::Suboptimal) {
        // OS-compositor layers share the frame's pacing (ADR-146 section 4, landing 5): they
        // present after the window's UI target, only on a frame that reached the screen and only
        // when their content changed. A layer target's presentation is not a recorded command, so
        // it stays beside the UI present rather than inside a graph pass. The shared helper records
        // the dirty-layer count in stats; the frame shape stays `UiThenLayers` because the UI
        // target did present.
        (void)detail::present_layers_for_frame(layers.registry, frame_graph.diagnostics_mutable(),
                                               stats, detail::LayerFrameShape::UiThenLayers);
        ++stats.presented;
        group->health_->frame_presented();
        if (full_repaint) {
            ++stats.full_repaints;
        }
        if (!present) {
            // Some drivers answer a resized surface with Suboptimal instead of OutOfDate and keep
            // scanning out the old-size image, so a size mismatch is as stale as OutOfDate.
            const hal::WindowMetrics now = window->metrics();
            // Oversized images cover the window by design: only an uncovered window is stale.
            const bool covered = swapchain->supports_oversized_present() &&
                                 now.physical_width <= swapchain->extent().width &&
                                 now.physical_height <= swapchain->extent().height;
            if (!covered && present_needs_repaint(false, true, swapchain->extent().width,
                                                  swapchain->extent().height, now.physical_width,
                                                  now.physical_height)) {
                recreate_swapchain();
                present_stale_ = true;
            }
        }
    } else if (present.error() == rhi::SwapchainError::OutOfDate) {
        // The frame never reached the screen, so the loop must not treat it as settled.
        recreate_swapchain();
        present_stale_ = true;
    } else if (present.error() == rhi::SwapchainError::DeviceLost) {
        return FrameResult::DeviceLost;
    }
    present_trace.end();
    // Sample after the submit so the reported timeline value includes this frame's signal; the
    // GPU may still be running it, which is exactly what frames_in_flight reports.
    sample_frame_sync();
    return FrameResult::Presented;
}

// Follows the window's physical size. A swapchain recreated at a new extent starts with undefined
// images, so the first frame on it is never damage-clipped, even when layout damage is empty.
void WindowHost::Impl::resize_swapchain(const hal::WindowMetrics& metrics) {
    if (swapchain == nullptr) {
        return;
    }
    const rhi::Extent2D before = swapchain->extent();
    swapchain->resize({metrics.physical_width, metrics.physical_height});
    if (before.width != metrics.physical_width || before.height != metrics.physical_height) {
        host->request_full_repaint();
    }
}

void WindowHost::Impl::sample_frame_sync() {
    if (swapchain == nullptr) {
        return;
    }
    const rhi::SwapchainFrameSync sync = swapchain->frame_sync();
    stats.timeline_value = sync.timeline_value;
    stats.frames_in_flight = sync.frames_in_flight;
    stats.slots_skipped = sync.slots_skipped;
}

runtime::FrameTimeSample WindowHost::Impl::observe_frame_time(double cpu_frame_time_ms) {
    // The selection rule and the capability bookkeeping live in detail::FrameTimeProbe; the host
    // records the verdict in stats and hands the raw numbers to the adaptive controller.
    overlay_meter.record(cpu_frame_time_ms, options.runtime.frame_budget_ms);
    // The budget gauges read the same presented-frame cost (Phase 1): one record per presented
    // frame, three atomic stores, beside the meter. Null when the app supplied no registry.
    if (frame_budget.has_value()) {
        frame_budget->record(cpu_frame_time_ms);
    }
    const detail::FrameTimeObservation observation = frame_time.observe(cpu_frame_time_ms);
    stats.frame_time_source = observation.sample.source;
    if (observation.sample.source == runtime::FrameTimeSource::Gpu) {
        ++stats.gpu_frame_time_samples;
    } else if (observation.counted_fallback()) {
        ++stats.gpu_frame_time_fallbacks;
    }
    host->observe_frame_time_sample(cpu_frame_time_ms, observation.gpu_frame_time_ms);
    return observation.sample;
}

} // namespace tessera::app
