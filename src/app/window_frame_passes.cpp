// SPDX-License-Identifier: MIT
//
// The two frame-graph pass bodies of the window frame (ADR-146 landing 3): the paint pass runs the
// batched 2D renderer (or a composing view transition) into the resolved target, and the compose
// pass presents that target into the acquired image through the configuration's chosen path. Moved
// out of window_frame.cpp so the frame path stays inside its file-size budget.

#include "tessera/hal/timer/steady_time.hpp"
#include "tessera/ui/paint/clipped_paint_sink.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "window_frame_graph.hpp"
#include "window_impl.hpp"
#include "window_vector.hpp"
#include "window_view_transition.hpp"

#include <cstdint>
#include <optional>

namespace tessera::app {

namespace hal = tessera::hal;
namespace rhi = tessera::rendering::rhi;

void WindowHost::Impl::record_frame_paint_pass(detail::FrameGraphFrameState& state) {
    // A transition whose root image hides the whole window replaces the paint pass: the UI under it
    // would never show. A refusal records nothing, so the new UI is painted below as usual.
    if (state.view_transition_compose && state.paint_target != nullptr &&
        view_transition != nullptr && view_transition->covers_window()) {
        rhi::RenderTargetDesc desc = state.desc;
        if (state.underlay_pass.hook != nullptr) {
            desc.load_op = rhi::LoadOp::Load;
        }
        if (view_transition->compose(*state.commands, *state.paint_target, desc, false)) {
            stats.painted_nodes = 0;
            stats.culled_subtrees = 0;
            return;
        }
        state.view_transition_compose = false;
    }
    const rendering::RedrawPlan& plan = frame_target.device_plan();
    if (state.partial) {
        rhi::RenderTargetDesc load = state.desc;
        load.load_op = rhi::LoadOp::Load;
        renderer()->begin_damaged(*state.commands, *state.paint_target, load, plan);
    } else {
        // A registered underlay painted (and owns the clear of) the target before this pass, so the
        // UI pass loads instead of clearing it away (ADR-146 landing 4, issue #1850).
        rhi::RenderTargetDesc desc = state.desc;
        if (state.underlay_pass.hook != nullptr) {
            desc.load_op = rhi::LoadOp::Load;
        }
        renderer()->begin(*state.commands, *state.paint_target, desc);
    }
    const ui::scale::ContentScale transform = apply_frame_transform(*renderer(), state.adaptive);
    stats.content_scale_x = transform.x;
    stats.content_scale_y = transform.y;
    sink()->begin_text_frame();
    sink()->set_vector_device_scale(device_scale);
    ui::paint::PaintContext context;
    context.glass.max_blur_radius = options.runtime.glass_max_blur_radius;
    context.glass.max_backdrop_area = options.runtime.glass_max_backdrop_area;
    context.text_metrics_source = text()->paint_metrics.get();
    context.device_scale = device_scale;
    if (options.runtime.cull_draws && device_scale > 0.0f) {
        context.cull =
            rhi::Rect{0.0f, 0.0f, static_cast<float>(state.scene_extent.width) / device_scale,
                      static_cast<float>(state.scene_extent.height) / device_scale};
        if (state.partial) {
            context.cull = detail::FrameTarget::damage_cull_rect(plan, device_scale);
        }
    }
    context.lcd_text =
        lcd_pipeline() != nullptr && aa_policy.text_mode == ui::scale::TextAaMode::LcdWhenEligible;
    std::optional<ui::paint::ClippedPaintSink> clipped;
    if (state.partial) {
        clipped.emplace(*sink(), plan.scissors, device_scale);
        if (!host->canvas_color().has_value()) {
            context.canvas = state.clear_color;
        }
    }
    const double paint_start_s = hal::steady_now_seconds();
    state.record_accum_ms += (paint_start_s - state.record_mark_s) * 1000.0;
    state.record_pre->end();
    const ui::paint::PaintStats painted =
        state.partial ? host->paint_scene(*clipped, context) : host->paint_scene(*sink(), context);
    state.record_mark_s = hal::steady_now_seconds();
    state.record_post->emplace(options.trace, "record", diagnostics::TraceCategory::Rhi,
                               stats.frames + 1, 0);
    stats.painted_nodes = static_cast<std::uint32_t>(painted.nodes);
    stats.culled_subtrees = static_cast<std::uint32_t>(painted.culled_subtrees);
    if (detail::VectorStack* const vectors = vector(); vectors != nullptr) {
        vectors->flush();
    }
    draw_diagnostics_overlay(state.full_repaint);
    renderer()->end();
    observe_offscreen();
    // The new UI is painted in full; the transition draws the old/new root pair and the groups
    // over it with the pass closed. A refusal ends the transition and leaves the new UI showing.
    if (state.view_transition_compose && state.paint_target != nullptr &&
        view_transition != nullptr) {
        (void)view_transition->compose(*state.commands, *state.paint_target, state.desc);
    }
}

void WindowHost::Impl::record_frame_compose_pass(detail::FrameGraphFrameState& state) {
    if (state.msaa) {
        renderer()->present_target(
            *state.commands, *state.image_target,
            detail::target_desc(state.presented, state.format, state.clear_color),
            *state.paint_target, *present_pipeline());
    } else if (state.offscreen) {
        state.commands->blit_target(*state.paint_target, *state.image_target, rhi::Filter::Linear);
    } else if (state.composite) {
        const detail::FrameTarget::CompositeResult composited =
            frame_target.composite(*device, *state.commands, *state.image_target, state.image_index,
                                   state.partial, state.scene_extent, state.slot);
        state.composite_damage_only = composited.damage_only;
        state.composite_probed = composited.probed;
    }
}

} // namespace tessera::app
