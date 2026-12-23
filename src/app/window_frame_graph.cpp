// SPDX-License-Identifier: MIT

#include "window_frame_graph.hpp"
#include "window_impl.hpp"
#include "window_view_transition.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

namespace tessera::app::detail {

namespace fg = tessera::rendering::frame_graph;
namespace rhi = tessera::rendering::rhi;

namespace {

constexpr fg::FrameGraphLimits kFrameGraphLimits{
    kFrameGraphMaxResources, kFrameGraphMaxPasses, 16, 4, 16, kFrameGraphMaxTransitions};

fg::ResourceDesc imported_resource(fg::ResourceKind kind, rhi::Extent2D extent,
                                   rhi::TextureFormat format, std::uint32_t sample_count,
                                   fg::ResourceState initial_state) {
    fg::ResourceDesc desc;
    desc.kind = kind;
    desc.lifetime = fg::ResourceLifetime::Imported;
    desc.extent = extent;
    desc.format = format;
    desc.sample_count = sample_count;
    desc.initial_state = initial_state;
    return desc;
}

} // namespace

WindowFrameGraph::WindowFrameGraph()
    : graph_(kFrameGraphLimits),
      cache_(kFrameGraphLimits) {
    // record_frame_graph() requires the scratch span to already hold the frame's transitions (it
    // sizes one batch by the compiled plan and never grows it), so the buffer is sized, not just
    // reserved: an empty vector would reject every frame whose plan has a transition.
    scratch_.resize(kFrameGraphMaxTransitions);
}

void WindowFrameGraph::begin() {
    graph_.reset();
}

bool WindowFrameGraph::compile(const fg::CompileDesc& desc) {
    const auto compiled = cache_.get(graph_, desc);
    if (!compiled || !(*compiled)->valid()) {
        return false;
    }
    // The configuration bits the planner set carry the hook presence (bits 32/64), so the
    // counters do not need a second source of truth.
    const bool underlay = (desc.key.configuration & 32U) != 0;
    const bool overlay = (desc.key.configuration & 64U) != 0;
    diagnostics_.record_plan(cache_.last_hit(), **compiled, desc.key.configuration, underlay,
                             overlay);
    return true;
}

bool WindowFrameGraph::record(rhi::CommandList& commands, FrameGraphFrameState& state,
                              tessera::diagnostics::TraceRecorder* trace, std::uint64_t frame) {
    const std::size_t slot = state.slot < kFramesInFlight ? state.slot : 0;
    bindings_.fill(fg::FrameGraphResourceBinding{});
    bindings_[0].target = state.paint_target;
    const fg::CompiledFrameGraph& plan = cache_.plan();
    if (plan.resource_count() > 1) {
        bindings_[1].target = state.image_target;
    }
    const std::size_t live_passes = plan.passes().size();
    const std::size_t pass_count =
        live_passes < kFrameGraphMaxPasses ? live_passes : kFrameGraphMaxPasses;
    for (std::size_t i = 0; i < pass_count; ++i) {
        pass_timings_[slot][i] = fg::FrameGraphPassTiming{};
    }
    pass_timing_count_[slot] = static_cast<std::uint32_t>(pass_count);
    pass_frame_[slot] = frame;

    fg::FrameGraphExecutionStats stats{};
    fg::FrameGraphRecordDiagnostics diagnostics;
    diagnostics.trace = trace;
    diagnostics.frame = frame;
    diagnostics.pass_timings = {pass_timings_[slot].data(), pass_count};
    diagnostics.stats = &stats;
    const bool recorded = fg::record_frame_graph(
        plan, commands,
        std::span<const fg::FrameGraphResourceBinding>{bindings_.data(), plan.resource_count()},
        scratch_, &diagnostics);
    if (recorded) {
        diagnostics_.record_execution(stats);
        diagnostics_.record_pass_timings(diagnostics.pass_timings);
    }
    return recorded;
}

void WindowFrameGraph::arm_pass_timestamps(rhi::CommandList& commands, std::size_t slot) {
    if (slot >= kFramesInFlight) {
        return;
    }
    const std::size_t live_passes = cache_.plan().passes().size();
    const auto count = static_cast<std::uint32_t>(
        live_passes < kFrameGraphMaxPasses ? live_passes : kFrameGraphMaxPasses);
    pass_timestamps_armed_[slot] =
        commands.begin_gpu_pass_timestamps(static_cast<std::uint32_t>(slot), count);
}

void WindowFrameGraph::read_completed_pass_timings(std::size_t slot, rhi::CommandList& commands,
                                                   tessera::diagnostics::TraceRecorder* trace) {
    if (slot >= kFramesInFlight) {
        return;
    }
    completed_ = CompletedPassTimings{};
    const std::uint32_t count = pass_timing_count_[slot];
    completed_.count = count;
    const bool armed = pass_timestamps_armed_[slot];
    std::uint32_t samples = 0;
    std::uint32_t unavailable = 0;
    for (std::uint32_t i = 0; i < count; ++i) {
        fg::FrameGraphPassTiming& timing = pass_timings_[slot][i];
        double gpu_ms = 0.0;
        if (armed && commands.gpu_pass_time_ms(i, gpu_ms)) {
            timing.gpu_ms = gpu_ms;
            timing.gpu_available = true;
            ++samples;
            if (trace != nullptr && trace->active()) {
                trace->complete(timing.name, tessera::diagnostics::TraceCategory::Gpu,
                                static_cast<std::uint64_t>(gpu_ms * 1000.0 + 0.5),
                                tessera::diagnostics::TraceTrack::Gpu, pass_frame_[slot], 0);
            }
        } else {
            ++unavailable;
        }
        completed_.timings[i] = timing;
    }
    completed_.gpu_samples = samples;
    completed_.gpu_unavailable = unavailable;
    diagnostics_.record_gpu_samples(samples, unavailable);
    pass_timestamps_armed_[slot] = false;
    pass_timing_count_[slot] = 0;
}

} // namespace tessera::app::detail

namespace tessera::app {

namespace fg = tessera::rendering::frame_graph;

void WindowHost::Impl::frame_graph_paint_entry(void* user, const fg::FrameGraphPassContext&) {
    auto* state = static_cast<detail::FrameGraphFrameState*>(user);
    auto* self = static_cast<WindowHost::Impl*>(state->owner);
    self->record_frame_paint_pass(*state);
}

void WindowHost::Impl::frame_graph_compose_entry(void* user, const fg::FrameGraphPassContext&) {
    auto* state = static_cast<detail::FrameGraphFrameState*>(user);
    auto* self = static_cast<WindowHost::Impl*>(state->owner);
    self->record_frame_compose_pass(*state);
}

// The per-slot offscreen target the adaptive, glass and 4x paths share (moved here with the
// planner): a refused allocation reports a skipped frame rather than a mismatched pass.
bool WindowHost::Impl::ensure_scaled_target(std::size_t frame_slot, rhi::Extent2D extent,
                                            std::uint32_t sample_count) {
    if (swapchain == nullptr || device == nullptr) {
        return false;
    }
    bool fallback = false;
    rhi::RenderTarget* target = scaled_targets.ensure(
        *device, frame_slot, extent, swapchain->format(),
        detail::frame_clear_color(translucent_presentation, host->canvas_color()), sample_count,
        fallback);
    if (fallback) {
        ++stats.scale_fallbacks;
    }
    return target != nullptr;
}

bool WindowHost::Impl::prepare_frame_graph(std::size_t frame_slot, const rhi::Extent2D& presented,
                                           const ui::scale::AdaptiveTargetExtent& adaptive,
                                           bool partial_candidate, bool view_transition_compose,
                                           bool full_repaint, detail::FrameGraphFrameState& state) {
    using detail::FrameGraphFrameState;
    if (swapchain == nullptr || device == nullptr) {
        return false;
    }
    state.owner = this;
    state.presented = presented;
    state.adaptive = adaptive;
    state.format = swapchain->format();
    state.clear_color = detail::frame_clear_color(translucent_presentation, host->canvas_color());
    state.full_repaint = full_repaint;
    state.view_transition_compose = view_transition_compose;
    state.slot = frame_slot;
    state.paint_target = nullptr;
    state.offscreen = false;
    state.msaa = false;
    state.scaled = false;
    state.composite = false;
    state.composite_damage_only = false;
    state.composite_probed = false;

    // A composing view transition draws its layers over the painted new UI, which needs a target
    // that is not the presentable image: the persistent frame target when the mode keeps one, else
    // a window-sized offscreen target blitted to the image.
    state.msaa = presentation_sample_count_ > 1;
    state.scaled = adaptive.scaled && scaled_targets.resample_supported() &&
                   ensure_scaled_target(frame_slot, adaptive.extent,
                                        state.msaa ? presentation_sample_count_ : 1U);
    if (state.msaa && !state.scaled &&
        !ensure_scaled_target(frame_slot, presented, presentation_sample_count_)) {
        return false;
    }
    const bool glass_frame = !state.scaled && !state.msaa && root.glass_subtree() &&
                             scaled_targets.resample_supported() &&
                             ensure_scaled_target(frame_slot, presented);
    const bool compose_offscreen =
        view_transition_compose && !state.scaled && !state.msaa && !glass_frame &&
        options.runtime.frame_target != tessera::FrameTargetMode::Always &&
        scaled_targets.resample_supported() && ensure_scaled_target(frame_slot, presented);
    state.offscreen = state.scaled || glass_frame || state.msaa || compose_offscreen;
    state.desc = detail::target_desc(presented, state.format, state.clear_color);
    if (state.offscreen) {
        state.paint_target = scaled_targets.get(frame_slot);
        if (state.paint_target == nullptr) {
            return false;
        }
        state.desc = detail::target_desc(state.paint_target->extent(), state.format,
                                         state.clear_color, state.paint_target->sample_count());
        frame_target.invalidate();
    } else {
        bool no_frame_in_flight = true;
        for (const auto& list : in_flight) {
            no_frame_in_flight = no_frame_in_flight && (list == nullptr || list->is_complete());
        }
        frame_target.collect(no_frame_in_flight);
        const tessera::FrameTargetMode mode = options.runtime.frame_target;
        const bool wants_target = mode == tessera::FrameTargetMode::Always ||
                                  (mode == tessera::FrameTargetMode::Hybrid && partial_candidate);
        if (wants_target && frame_target.copy_supported()) {
            bool fallback = false;
            state.paint_target =
                frame_target.ensure(*device, presented, state.format, state.clear_color, fallback);
            state.composite = state.paint_target != nullptr;
            if (fallback) {
                ++stats.frame_target_fallbacks;
            }
        }
        if (!state.composite) {
            frame_target.invalidate();
        }
    }

    frame_graph.begin();
    detail::WindowFrameGraph& graph = frame_graph;
    fg::FrameGraph& builder = graph.builder();
    const bool has_compose = state.offscreen || state.composite;
    fg::ResourceDesc paint_desc;
    if (has_compose) {
        paint_desc = detail::imported_resource(
            fg::ResourceKind::RenderTarget, state.paint_target->extent(), state.format,
            state.paint_target->sample_count(), fg::ResourceState::ColorAttachment);
    } else {
        paint_desc = detail::imported_resource(fg::ResourceKind::PresentTarget, presented,
                                               state.format, 1, fg::ResourceState::ColorAttachment);
    }
    const auto paint_resource = builder.add_resource(paint_desc);
    if (!paint_resource) {
        return false;
    }
    // The underlay hooks (ADR-146 landing 4, issue #1850) write the same frame-target resource as
    // the paint pass, so the compiler's write/write and write/read edges place them strictly before
    // and after the paint pass. An inactive hook declares no pass, leaving the plain configuration.
    state.underlay_pass.hook = underlay_hook.active() ? &underlay_hook : nullptr;
    state.overlay_pass.hook = overlay_hook.active() ? &overlay_hook : nullptr;
    state.underlay_pass.device = device;
    state.overlay_pass.device = device;
    state.underlay_pass.presented = presented;
    state.overlay_pass.presented = presented;
    state.underlay_pass.clear_color = state.clear_color;
    state.overlay_pass.clear_color = state.clear_color;
    if (!detail::add_frame_layer_pass(builder, state.underlay_pass, "underlay", *paint_resource)) {
        return false;
    }
    const fg::ResourceAccess paint_write[]{
        fg::ResourceAccess{*paint_resource, fg::ResourceState::ColorAttachment}};
    fg::PassDesc paint_pass;
    paint_pass.kind = fg::PassKind::Graphics;
    paint_pass.self_managed = true;
    paint_pass.side_effect = true;
    paint_pass.name = "paint";
    paint_pass.writes = paint_write;
    paint_pass.record = &frame_graph_paint_entry;
    paint_pass.user = &state;
    if (!builder.add_pass(paint_pass)) {
        return false;
    }
    if (!detail::add_frame_layer_pass(builder, state.overlay_pass, "overlay", *paint_resource)) {
        return false;
    }
    if (has_compose) {
        const auto image_resource = builder.add_resource(detail::imported_resource(
            fg::ResourceKind::PresentTarget, presented, state.format, 1,
            state.msaa ? fg::ResourceState::ColorAttachment : fg::ResourceState::TransferDst));
        if (!image_resource) {
            return false;
        }
        const fg::ResourceAccess compose_reads[]{
            fg::ResourceAccess{*paint_resource, state.msaa ? fg::ResourceState::ShaderRead
                                                           : fg::ResourceState::TransferSrc}};
        const fg::ResourceAccess compose_writes[]{
            fg::ResourceAccess{*image_resource, state.msaa ? fg::ResourceState::ColorAttachment
                                                           : fg::ResourceState::TransferDst}};
        fg::PassDesc compose_pass;
        compose_pass.kind = state.msaa ? fg::PassKind::Graphics : fg::PassKind::Transfer;
        compose_pass.self_managed = true;
        compose_pass.side_effect = true;
        compose_pass.name = "compose";
        compose_pass.reads = compose_reads;
        compose_pass.writes = compose_writes;
        compose_pass.record = &frame_graph_compose_entry;
        compose_pass.user = &state;
        if (!builder.add_pass(compose_pass)) {
            return false;
        }
    }
    fg::CompileDesc compile_desc;
    compile_desc.key.extent = presented;
    // A render-scale, glass or MSAA target changes the declared paint resource's extent without
    // changing the presented extent, so the plan cache must see it.
    compile_desc.key.target_extent =
        state.paint_target != nullptr ? state.paint_target->extent() : presented;
    compile_desc.key.format = state.format;
    compile_desc.key.sample_count =
        state.paint_target != nullptr ? state.paint_target->sample_count() : 1U;
    compile_desc.key.configuration =
        (state.offscreen ? 1U : 0U) | (state.msaa ? 2U : 0U) | (state.scaled ? 4U : 0U) |
        (state.composite ? 8U : 0U) | (state.view_transition_compose ? 16U : 0U) |
        (state.underlay_pass.hook != nullptr ? 32U : 0U) |
        (state.overlay_pass.hook != nullptr ? 64U : 0U) |
        (state.underlay_pass.hook != nullptr &&
                 state.underlay_pass.hook->usage == FrameLayerUsage::TransferWrite
             ? 128U
             : 0U) |
        (state.overlay_pass.hook != nullptr &&
                 state.overlay_pass.hook->usage == FrameLayerUsage::TransferWrite
             ? 256U
             : 0U);
    return graph.compile(compile_desc);
}

// The frame target's pixels, for the view-transition and parity tests (moved here with the frame
// target's planning when the paint-target decision became the graph configuration).
std::optional<CapturedFrame> WindowHost::capture_frame_target() {
    if (impl_ == nullptr || impl_->device == nullptr) {
        return std::nullopt;
    }
    const rhi::RenderTarget* target = impl_->frame_target.get();
    auto pixels = impl_->frame_target.read_back(*impl_->device);
    if (target == nullptr || !pixels) {
        return std::nullopt;
    }
    CapturedFrame frame;
    frame.width = target->extent().width;
    frame.height = target->extent().height;
    frame.rgba = std::move(*pixels);
    frame.bgra = target->format() == rhi::TextureFormat::B8G8R8A8Unorm ||
                 target->format() == rhi::TextureFormat::B8G8R8A8Srgb;
    return frame;
}

// --- underlay/overlay hook registration (ADR-146 landing 4, issue #1850) -----------------------
// The window-side half of the hooks: registration and the per-iteration `wants_frame` poll. The
// graph pass declaration and its record trampoline live in frame_layer_pass.cpp, shared with the
// null-backend test without a window.

void WindowHost::set_underlay_hook(FrameLayerHook hook) {
    impl_->underlay_hook = hook;
}

void WindowHost::set_overlay_hook(FrameLayerHook hook) {
    impl_->overlay_hook = hook;
}

bool WindowHost::Impl::poll_layer_hooks() {
    // Polled before the frame decision. A request becomes a full repaint because a raw RHI hook
    // declares no damage regions: repainting a subset could leave its changed pixels stale, and a
    // full plan is always correct. Mere registration is not a request, so a settled scene with a
    // non-requesting hook keeps its idle park and presents nothing.
    // A font hold that just ended is a request too: the iteration's tick was taken before it.
    bool requested = std::exchange(font_hold.frame_due, false);
    for (const FrameLayerHook* hook : {&underlay_hook, &overlay_hook}) {
        if (hook->active() && hook->wants_frame != nullptr && hook->wants_frame(hook->user)) {
            requested = true;
        }
    }
    // OS-compositor layers are deliberately not polled here: a dirty visible layer is its own
    // frame cause and presents on a layer-only frame, so it must not request a UI repaint or enter
    // the UI damage/redraw plan (ADR-146 landing 5 follow-up). The driver reads
    // `layers.registry.wants_frame()` when it chooses the frame shape.
    if (requested) {
        host->request_full_repaint();
    }
    return requested;
}

} // namespace tessera::app
