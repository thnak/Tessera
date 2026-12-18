// SPDX-License-Identifier: MIT
//
// The window driver's view-transition wiring (docs/specs/view-transitions-v1.md, issue #1810): it
// ticks the UI-side controller at frame boundaries with the window's facts, renders the committed
// new UI into the offscreen image B, composites the old image A and B through the built-in effect
// into the readable persistent frame target, and keeps the loop awake only while composing.

#include "tessera/rendering/gpu/view_transition_compose.hpp"
#include "tessera/rendering/gpu/view_transition_images.hpp"
#include "tessera/ui/animation/view_transition.hpp"
#include "tessera/ui/frame/view_transition_host.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "window_config.hpp"
#include "window_impl.hpp"
#include "window_vector.hpp"
#include "window_view_transition.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <utility>

namespace tessera::app {
namespace {

namespace animation = tessera::ui::animation;
namespace gpu = tessera::rendering::gpu;

// Reopens the persistent frame target's pass from GlassCompositor's seam. The pass loads what the
// target already holds: the compositor draws its base layer first and breaks the pass again for
// the upper layer, so a clearing reopen would erase the base between the two draws.
struct ComposeSeam {
    rhi::CommandList* commands = nullptr;
    rhi::RenderTarget* target = nullptr;
    rhi::RenderTargetDesc desc;
    static void reopen(void* context) {
        auto* self = static_cast<ComposeSeam*>(context);
        self->commands->begin_render_pass(*self->target, self->desc);
    }
};

} // namespace

WindowHost::Impl::ViewTransition::ViewTransition(WindowHost::Impl& source)
    : owner(source) {}

WindowHost::Impl::ViewTransition::~ViewTransition() = default;

void WindowHost::Impl::ViewTransition::init() {
    release();
    if (owner.device == nullptr || owner.group == nullptr || owner.swapchain == nullptr) {
        return;
    }
    gpu::GlassPipelines pipes;
    pipes.blur = owner.group->glass_blur_pipeline();
    pipes.composite = owner.group->glass_composite_pipeline();
    if (pipes.blur == nullptr || pipes.composite == nullptr) {
        return;
    }
    gpu::OffscreenTargetPoolConfig pool;
    pool.max_targets = std::max<std::uint32_t>(
        2u, std::min<std::uint32_t>(owner.options.runtime.glass_max_blur_targets, 16u));
    pool.max_bytes = window_offscreen_max_bytes(owner.options.runtime);
    pool.idle_trim_frames = 0;
    auto new_glass =
        std::make_unique<gpu::GlassCompositor>(*owner.device, pipes, pool, gpu::GlassLimits{});
    if (!new_glass->layers_configured()) {
        return;
    }
    // The pool format must be this swapchain's before the controller acquires images at a tick
    // boundary; frame index zero holds nothing and only seeds the format.
    new_glass->begin_frame(0, detail::kFramesInFlight, owner.swapchain->format());
    auto new_images = std::make_unique<gpu::ViewTransitionImages>(new_glass->pool());
    auto new_compositor = std::make_unique<gpu::ViewTransitionCompositor>(
        *new_glass, *new_images, owner.group->view_transition_pipeline());
    auto new_textures = std::make_unique<ui::frame::GpuViewTransitionTextures>(*new_images);
    auto new_controller = std::make_unique<animation::ViewTransitionController>(new_textures.get());
    diagnostics::Logger* const logger =
        owner.options.logger != nullptr ? owner.options.logger : &owner.own_logger;
    auto new_reporter = std::make_unique<ui::frame::ViewTransitionReporter>(logger);
    glass = std::move(new_glass);
    images = std::move(new_images);
    compositor = std::move(new_compositor);
    textures = std::move(new_textures);
    controller = std::move(new_controller);
    reporter = std::move(new_reporter);
    frame_index = 0;
    now_s = 0.0;
    last_now_s = 0.0;
}

void WindowHost::Impl::ViewTransition::release() {
    if (controller != nullptr) {
        if (controller->state() == animation::ViewTransitionState::Composing) {
            // A device generation change or swapchain recreation skips a running transition; its
            // completions resolve at this tick boundary, like any other skip.
            controller->abort(animation::ViewTransitionSkipReason::Capture);
            try {
                controller->tick(last_now_s);
            } catch (const std::exception&) {
                // The controller already skipped the transition; nothing may escape teardown.
            }
            if (reporter != nullptr) {
                (void)reporter->observe(*controller, owner.stats.frames);
            }
        }
        controller->shutdown();
    }
    controller.reset();
    reporter.reset();
    compositor.reset();
    textures.reset();
    images.reset();
    glass.reset();
    frame_index = 0;
}

void WindowHost::Impl::ViewTransition::sync_environment(bool visible) {
    if (controller == nullptr) {
        return;
    }
    animation::ViewTransitionEnvironment env;
    if (owner.window != nullptr) {
        const hal::WindowMetrics metrics = owner.window->metrics();
        env.width = static_cast<float>(metrics.logical_width);
        env.height = static_cast<float>(metrics.logical_height);
        env.dpi_scale = std::isfinite(owner.device_scale) && owner.device_scale > 0.0f
                            ? owner.device_scale
                            : 1.0f;
        // Occluded, minimized and hidden windows skip rather than pause, whatever the pause policy
        // says: a resumed window must never show a stale old image (section 8).
        env.visible = visible && !owner.paused() && !owner.hidden_by_app_ && !metrics.occluded &&
                      !metrics.minimized && metrics.physical_width > 0 &&
                      metrics.physical_height > 0;
    }
    env.reduced_motion = owner.motion.reduced();
    env.battery_saver = owner.options.runtime.power_policy == PowerPolicy::PowerSave;
    env.low_power = owner.host != nullptr && owner.host->low_power();
    env.has_pointer = has_pointer;
    env.pointer_x = pointer_x;
    env.pointer_y = pointer_y;
    const std::uint32_t mb =
        std::min<std::uint32_t>(owner.options.runtime.view_transition_max_mb, 4096u);
    env.max_texture_bytes = static_cast<std::uint64_t>(mb) * 1024ull * 1024ull;
    env.bytes_per_pixel = 4;
    controller->set_environment(env);
}

void WindowHost::Impl::ViewTransition::tick(double now_seconds, bool visible) {
    if (controller == nullptr) {
        return;
    }
    sync_environment(visible);
    const bool update_pending = controller->has_pending();
    try {
        controller->tick(now_seconds);
    } catch (const std::exception&) {
        // The controller skipped the transition and applied the state changes made before the
        // throwing update; the driver keeps its loop alive (the nearest error boundary is the
        // app's).
    }
    if (update_pending && owner.host != nullptr) {
        // A change inside a startViewTransition update lands at once (section 3.7).
        owner.host->snap_layout_motion();
    }
    last_now_s = now_seconds;
    if (reporter != nullptr) {
        (void)reporter->observe(*controller, owner.stats.frames);
    }
    if (owner.host != nullptr &&
        (controller->full_damage() ||
         controller->state() == animation::ViewTransitionState::Composing)) {
        owner.host->request_full_repaint();
    }
    if (owner.loop != nullptr &&
        (controller->needs_tick() || controller->has_pending_resolutions())) {
        owner.loop->mark_render_dirty();
    }
}

void WindowHost::Impl::ViewTransition::resolve_abort() {
    if (controller == nullptr) {
        return;
    }
    try {
        controller->tick(last_now_s);
    } catch (const std::exception&) {
        // An abort never runs an update; this only drains the deferred skip completions.
    }
    if (reporter != nullptr) {
        (void)reporter->observe(*controller, owner.stats.frames);
    }
}

void WindowHost::Impl::ViewTransition::abort_capture() {
    if (controller != nullptr) {
        controller->abort(animation::ViewTransitionSkipReason::Capture);
        resolve_abort();
    }
}

bool WindowHost::Impl::ViewTransition::due() const noexcept {
    return controller != nullptr &&
           (controller->needs_tick() || controller->has_pending_resolutions());
}

bool WindowHost::Impl::ViewTransition::composing() const noexcept {
    return controller != nullptr && images != nullptr && images->held() &&
           controller->state() == animation::ViewTransitionState::Composing;
}

bool WindowHost::Impl::ViewTransition::needs_frames() const noexcept {
    return controller != nullptr && controller->needs_tick();
}

bool WindowHost::Impl::ViewTransition::no_frame_in_flight() const noexcept {
    for (const auto& list : owner.in_flight) {
        if (list != nullptr && !list->is_complete()) {
            return false;
        }
    }
    return true;
}

double WindowHost::Impl::ViewTransition::now_seconds(double dt) {
    if (owner.options.view_transition_clock != nullptr) {
        return owner.options.view_transition_clock->now_seconds();
    }
    if (dt > 0.0) {
        now_s += dt;
    }
    return now_s;
}

double WindowHost::Impl::ViewTransition::clock_or_last() const {
    if (owner.options.view_transition_clock != nullptr) {
        return owner.options.view_transition_clock->now_seconds();
    }
    return last_now_s;
}

bool WindowHost::Impl::ViewTransition::prepare_target(rhi::Extent2D presented,
                                                      rhi::TextureFormat format,
                                                      rhi::Color clear_color) {
    if (!composing() || compositor == nullptr || images == nullptr || owner.device == nullptr ||
        owner.presentation_sample_count_ > 1) {
        return false;
    }
    const rhi::Extent2D image_extent = images->extent();
    if (image_extent.width == 0 || image_extent.height == 0 ||
        image_extent.width != presented.width || image_extent.height != presented.height) {
        return false;
    }
    // The first composed frame captures the previous presented frame from this target; a target
    // that does not hold it (or was replaced) cannot start the transition.
    if (!images->old_captured() && !owner.frame_target.content_valid()) {
        return false;
    }
    if (!owner.frame_target.copy_supported()) {
        return false;
    }
    owner.frame_target.collect(no_frame_in_flight());
    bool fallback = false;
    rhi::RenderTarget* target =
        owner.frame_target.ensure(*owner.device, presented, format, clear_color, fallback);
    if (target == nullptr || fallback) {
        return false;
    }
    if (target->extent().width != image_extent.width ||
        target->extent().height != image_extent.height || target->sample_count() != 1 ||
        target->format() != format) {
        return false;
    }
    return compositor->can_compose(*target);
}

void WindowHost::Impl::ViewTransition::rotate() {
    if (glass == nullptr || owner.swapchain == nullptr) {
        return;
    }
    ++frame_index;
    glass->begin_frame(frame_index, detail::kFramesInFlight, owner.swapchain->format());
    if (compositor != nullptr) {
        compositor->begin_frame(frame_index);
    }
}

void WindowHost::Impl::ViewTransition::trim() {
    if (glass == nullptr) {
        return;
    }
    if (controller != nullptr && controller->needs_tick()) {
        return;
    }
    if (!no_frame_in_flight() || glass->pool_stats().bytes == 0) {
        return;
    }
    glass->trim(true);
}

bool WindowHost::Impl::ViewTransition::record_frame(rhi::CommandList& commands,
                                                    rhi::RenderTarget& target,
                                                    rhi::TextureFormat format,
                                                    rhi::Color clear_color) {
    if (!composing() || compositor == nullptr || images == nullptr || owner.renderer() == nullptr ||
        owner.sink() == nullptr || owner.host == nullptr) {
        return false;
    }
    const ui::frame::ViewTransitionFramePlan plan = ui::frame::plan_view_transition_frame(
        *controller, *images, owner.device_scale, compositor->circle_clip_supported());
    if (plan.kind != ui::frame::ViewTransitionFrameKind::Compose) {
        return false;
    }
    if (plan.capture_old) {
        if (!owner.frame_target.content_valid()) {
            abort_capture();
            return false;
        }
        if (!ui::frame::capture_view_transition_old(*controller, *compositor, plan, commands,
                                                    target)) {
            resolve_abort();
            return false;
        }
    }
    rhi::RenderTarget* new_image = compositor->begin_new_image();
    if (new_image == nullptr) {
        abort_capture();
        return false;
    }
    const rhi::Extent2D image_extent = images->extent();
    rhi::RenderTargetDesc new_desc = compositor->new_image_desc();
    new_desc.clear_color = clear_color;
    rendering::gpu::Batched2DRenderer* const renderer = owner.renderer();
    renderer->begin(commands, *new_image, new_desc);
    const ui::scale::AdaptiveTargetExtent unscaled{image_extent, image_extent, false, 1.0f, 1.0f};
    const ui::scale::ContentScale transform = owner.apply_frame_transform(*renderer, unscaled);
    owner.stats.content_scale_x = transform.x;
    owner.stats.content_scale_y = transform.y;
    owner.sink()->begin_text_frame();
    owner.sink()->set_vector_device_scale(owner.device_scale);
    ui::paint::PaintContext context;
    context.glass.max_blur_radius = owner.options.runtime.glass_max_blur_radius;
    context.glass.max_backdrop_area = owner.options.runtime.glass_max_backdrop_area;
    if (const detail::TextStack* const stack = owner.text(); stack != nullptr) {
        context.text_metrics_source = stack->paint_metrics.get();
    }
    context.device_scale = owner.device_scale;
    if (owner.options.runtime.cull_draws && owner.device_scale > 0.0f) {
        context.cull =
            rhi::Rect{0.0f, 0.0f, static_cast<float>(image_extent.width) / owner.device_scale,
                      static_cast<float>(image_extent.height) / owner.device_scale};
    }
    context.lcd_text = owner.lcd_pipeline() != nullptr &&
                       owner.aa_policy.text_mode == ui::scale::TextAaMode::LcdWhenEligible;
    const ui::paint::PaintStats painted = owner.host->paint_scene(*owner.sink(), context);
    owner.stats.painted_nodes = static_cast<std::uint32_t>(painted.nodes);
    owner.stats.culled_subtrees = static_cast<std::uint32_t>(painted.culled_subtrees);
    if (detail::VectorStack* const vectors = owner.vector(); vectors != nullptr) {
        vectors->flush();
    }
    owner.draw_diagnostics_overlay(false);
    renderer->end();
    compositor->end_new_image();
    owner.observe_offscreen();

    const rhi::Extent2D extent = target.extent();
    rhi::RenderTargetDesc load_desc = detail::target_desc(extent, format, clear_color, 1);
    load_desc.load_op = rhi::LoadOp::Load;
    ComposeSeam seam{&commands, &target, load_desc};
    gpu::GlassCompositor::FrameContext frame;
    frame.commands = &commands;
    frame.target = &target;
    frame.desc = load_desc;
    frame.extent = extent;
    frame.scissor = rhi::Scissor{0, 0, extent.width, extent.height};
    frame.content_scale_x = transform.x;
    frame.content_scale_y = transform.y;
    frame.seam = gpu::GlassCompositor::PassSeam{&seam, &ComposeSeam::reopen};
    const bool composed =
        ui::frame::compose_view_transition_frame(*controller, *compositor, plan, frame);
    // The compositor reopens the target's pass through the seam on success and on its failure path;
    // close it either way so the caller's recording continues with the rest of the frame.
    commands.end_render_pass();
    if (!composed) {
        resolve_abort();
        return false;
    }
    return true;
}

animation::ViewTransitionHandle
WindowHost::start_view_transition(std::function<void()> update,
                                  const animation::ViewTransitionSpec& spec) {
    if (impl_ == nullptr || impl_->view_transition == nullptr ||
        impl_->view_transition->controller == nullptr) {
        return {};
    }
    impl_->view_transition->sync_environment(!impl_->paused());
    animation::ViewTransitionHandle handle =
        impl_->view_transition->controller->start(std::move(update), spec);
    if (impl_->loop != nullptr) {
        impl_->loop->mark_render_dirty();
    }
    return handle;
}

} // namespace tessera::app
