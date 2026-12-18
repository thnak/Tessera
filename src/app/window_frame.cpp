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
#include "window_impl.hpp"
#include "window_paint_target.hpp"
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
        in_flight[slot].reset();
        frame_target.frame_completed(slot); // its retention probe, if any, is readable now
    }

    // Adaptive render scale (docs/design/performance.md section 6, step 2): the scene may render
    // into a target of the presented pixel grid times the controller's renderScale, and the frame
    // is presented through it. The multiplier is read from the decision in force, so a change lands
    // at this frame boundary. At scale 1.0 the extents are equal and the frame takes the direct
    // path, byte for byte the full-quality frame. The offscreen choice itself (adaptive scale,
    // glass, 4x MSAA) is prepare_paint_target's, resolved before the image is acquired: a 4x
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
    const rhi::Color clear_color =
        detail::frame_clear_color(translucent_presentation, host->canvas_color());
    // A composing view transition owns this frame: A and B are composited into the readable
    // persistent frame target and copied into the acquired image. When that target cannot hold
    // the previous presented frame, the transition ends with the `capture` skip and the new UI is
    // painted directly in this frame with full damage.
    bool view_transition_compose = view_transition != nullptr && view_transition->composing();
    if (view_transition_compose &&
        !view_transition->prepare_target(presented, swapchain->format(), clear_color)) {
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
    std::optional<detail::PaintTarget> paint =
        prepare_paint_target(slot, presented, adaptive, candidate, view_transition_compose);
    if (!paint.has_value()) {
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
            if (view_transition_compose &&
                !view_transition->prepare_target(presented, swapchain->format(), clear_color)) {
                view_transition->abort_capture();
                view_transition_compose = false;
                full_repaint = true;
            }
            candidate = partial_candidate();
            paint =
                prepare_paint_target(slot, presented, adaptive, candidate, view_transition_compose);
            if (!paint.has_value()) {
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
    if (!paint->offscreen && !paint->composite) {
        paint->target = target;
    }
    const bool msaa = paint->msaa;
    rhi::RenderTarget* paint_target = paint->target;
    const rhi::RenderTargetDesc& desc = paint->desc;
    const bool offscreen = paint->offscreen;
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
    auto commands = device->create_command_list();
    // Arm the GPU timestamp pair before the first command is recorded. A false return (the probe
    // says timestamps are unusable, or the backend does not implement them) costs nothing and the
    // frame keeps the CPU signal.
    (void)commands->begin_gpu_timestamps(static_cast<std::uint32_t>(slot));
    // Retirement of transition images follows submitted frames: one rotation per command list.
    if (view_transition != nullptr && view_transition->glass != nullptr) {
        view_transition->rotate();
    }
    // ADR-083 follow-up 2: over a valid frame target a partial plan replays only its regions on
    // top of the previous frame (LoadOp::Load).
    bool partial =
        !view_transition_compose && paint->composite && candidate && frame_target.content_valid();
    bool composed_view_transition = false;
    if (view_transition_compose && paint_target != nullptr && view_transition != nullptr &&
        view_transition->controller != nullptr) {
        composed_view_transition =
            view_transition->record_frame(*commands, *paint_target, desc.format, clear_color);
        if (!composed_view_transition) {
            // The transition aborted with `capture`: paint the new UI directly in this frame.
            partial = false;
        }
    }
    if (!composed_view_transition) {
        const rendering::RedrawPlan& plan = frame_target.device_plan();
        if (partial) {
            rhi::RenderTargetDesc load = desc;
            load.load_op = rhi::LoadOp::Load;
            renderer()->begin_damaged(*commands, *paint_target, load, plan);
        } else {
            renderer()->begin(*commands, *paint_target, desc);
        }
        // CSS -> target: the device scale composed with the adaptive target/presented factor.
        // Positions, clip rects and the T1 CSS-sized text quads all take it; at 1.0 it is not
        // applied at all.
        const ui::scale::ContentScale transform = apply_frame_transform(*renderer(), adaptive);
        stats.content_scale_x = transform.x;
        stats.content_scale_y = transform.y;
        sink()->begin_text_frame();
        // The vector raster extent follows this window's scale, which changes with its monitor.
        sink()->set_vector_device_scale(device_scale);
        // A presented frame is a full redraw (swapchain images are not preserved); glass limits are
        // the style sync's.
        ui::paint::PaintContext context;
        context.glass.max_blur_radius = options.runtime.glass_max_blur_radius;
        context.glass.max_backdrop_area = options.runtime.glass_max_backdrop_area;
        context.text_metrics_source = text()->paint_metrics.get();
        context.device_scale = device_scale;
        if (options.runtime.cull_draws && device_scale > 0.0f) {
            // A presented frame repaints the whole target, but a node whose painted reach misses
            // the window contributes no pixel to it, so the pass skips it (and, behind a clip, its
            // whole subtree) without resolving a style: the same rule the frame pipeline applies to
            // a full redraw (issue #257). Without it a 1000-row scroll list paid for all 3000 nodes
            // on every frame (issue #1142). The rect is the window in the scene's logical
            // coordinates.
            context.cull =
                rhi::Rect{0.0f, 0.0f, static_cast<float>(scene_extent.width) / device_scale,
                          static_cast<float>(scene_extent.height) / device_scale};
            if (partial) {
                context.cull = detail::FrameTarget::damage_cull_rect(plan, device_scale);
            }
        }
        context.lcd_text = lcd_pipeline() != nullptr &&
                           aa_policy.text_mode == ui::scale::TextAaMode::LcdWhenEligible;
        std::optional<ui::paint::ClippedPaintSink> clipped;
        if (partial) {
            clipped.emplace(*sink(), plan.scissors, device_scale);
            // A full redraw starts from the pass clear; a partial one keeps the old pixels, so
            // without a canvas the regions are filled with the same opaque clear color first.
            if (!host->canvas_color().has_value()) {
                context.canvas = clear_color;
            }
        }
        // Exclude the host's paint pass from the record bracket: paint_scene emits the draw-list
        // ops into the sink and is already timed as `paint_ms` by AppHost::paint_scene.
        const double paint_start_s = hal::steady_now_seconds();
        record_accum_ms += (paint_start_s - record_mark_s) * 1000.0;
        record_pre.end();
        const ui::paint::PaintStats painted =
            partial ? host->paint_scene(*clipped, context) : host->paint_scene(*sink(), context);
        record_mark_s = hal::steady_now_seconds();
        record_post.emplace(options.trace, "record", diagnostics::TraceCategory::Rhi,
                            stats.frames + 1, 0);
        stats.painted_nodes = static_cast<std::uint32_t>(painted.nodes);
        stats.culled_subtrees = static_cast<std::uint32_t>(painted.culled_subtrees);
        // The last SVG acquire of this frame has happened: submit the queued GPU rasters now, so
        // they are ahead of the draw list that samples their textures.
        if (detail::VectorStack* const vectors = vector(); vectors != nullptr) {
            vectors->flush();
        }
        draw_diagnostics_overlay(full_repaint);
        renderer()->end();
        observe_offscreen();
    }
    if (msaa) {
        // A 4x target's multisample image is not a copy/blit source, so the frame is presented
        // through its resolved image instead (RHI 1.3 sampled target): one full-target quad on the
        // single-sample, no-blend present pipeline. This is the GPU-only present path - the POC's
        // CPU readback bridge is not used. The same submission still carries the acquire wait and
        // the present semaphore, exactly like a render pass into the acquired image would.
        renderer()->present_target(*commands, *target,
                                   detail::target_desc(presented, swapchain->format(), clear_color),
                                   *paint_target, *present_pipeline());
    } else if (offscreen) {
        // The same submission records the resample into the acquired image, so it carries the
        // acquire wait and the present semaphore exactly like a render pass into that image would.
        commands->blit_target(*scaled_targets.get(slot), *target, rhi::Filter::Linear);
    } else if (paint->composite) {
        // ADR-083: the frame target (cleared and painted at the presented extent, so the area
        // outside an oversized window region is canvas too) is copied 1:1 into the acquired image:
        // only what the image misses once retention is verified, else all of it.
        const detail::FrameTarget::CompositeResult composited = frame_target.composite(
            *device, *commands, *target, *image, partial, scene_extent, slot);
        ++stats.frame_target_frames;
        stats.frame_target_partial_frames += partial ? 1U : 0U;
        stats.frame_target_damage_copies += composited.damage_only ? 1U : 0U;
        stats.frame_target_canary_probes += composited.probed ? 1U : 0U;
    }
    if (!paint->composite) {
        frame_target.note_direct(*image);
    }
    stats.frame_target_retention = static_cast<std::uint8_t>(frame_target.canary().verdict());
    stats.render_scale = host->adaptive_quality().render_scale;
    stats.present_extent = presented;
    stats.target_extent = paint_target->extent();
    stats.device_scale = device_scale;
    stats.aa_policy = aa_policy;
    stats.sample_count = presentation_sample_count_;
    if (paint->scaled) {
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
    stats.vector_draws = sink()->vector_stats().draws;
    stats.path_draws = sink()->path_stats().draws;

    diagnostics::TraceSpan present_trace(options.trace, "present", diagnostics::TraceCategory::Rhi,
                                         stats.frames, 0);
    const auto present = swapchain->present(*image);
    if (present || present.error() == rhi::SwapchainError::Suboptimal) {
        ++stats.presented;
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
