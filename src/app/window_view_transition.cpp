// SPDX-License-Identifier: MIT
//
// The window driver's view-transition wiring (docs/specs/view-transitions-v1.md, issues #1810 and
// #1811). The host's controller runs the transition; this file attaches the GPU renderer to it,
// tells the host the window facts it cannot know, submits the offscreen captures a host frame
// recorded, composites the root pair and the shared-element groups over the painted new UI, and
// keeps the loop awake only while composing.

#include "tessera/app/view_transition_gpu.hpp"
#include "tessera/hal/timer/steady_time.hpp"
#include "tessera/ui/animation/view_transition.hpp"
#include "tessera/ui/frame/view_transition_host.hpp"
#include "window_config.hpp"
#include "window_impl.hpp"
#include "window_vector.hpp"
#include "window_view_transition.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <utility>

namespace tessera::app {
namespace animation = tessera::ui::animation;

// Vector icons queue GPU work on the window's vector stack while the sink paints; the capture
// passes must flush it before they end, exactly like the frame's own paint pass does.
void WindowHost::Impl::ViewTransition::flush_vectors(void* context) {
    auto* self = static_cast<ViewTransition*>(context);
    if (detail::VectorStack* const vectors = self->owner.vector(); vectors != nullptr) {
        vectors->flush();
    }
}

WindowHost::Impl::ViewTransition::ViewTransition(WindowHost::Impl& source)
    : owner(source) {}

WindowHost::Impl::ViewTransition::~ViewTransition() = default;

void WindowHost::Impl::ViewTransition::init() {
    release();
    if (owner.device == nullptr || owner.group == nullptr || owner.swapchain == nullptr ||
        owner.host == nullptr || owner.renderer() == nullptr || owner.sink() == nullptr) {
        return;
    }
    ViewTransitionGpuConfig config;
    config.max_bytes = window_offscreen_max_bytes(owner.options.runtime);
    config.format = owner.swapchain->format();
    // Retirement is counted in submitted frames (frame_index below), and a target is stamped with
    // the number of the frame being prepared, so a target is only free once one frame more than
    // the slot contract has been submitted after its last use.
    config.frames_in_flight = detail::kFramesInFlight + 1;
    config.max_shared_elements = owner.options.runtime.view_transition_max_shared_elements;
    config.circle_clip_pipeline = owner.group->view_transition_pipeline();
    auto renderer =
        std::make_unique<ViewTransitionGpu>(*owner.device, *owner.renderer(), *owner.sink(),
                                            owner.group->shared_element_pipeline(), config);
    if (!renderer->supported()) {
        return;
    }
    renderer->set_after_paint(this, &flush_vectors);
    renderer->attach(*owner.host, owner.host->root_node());
    diagnostics::Logger* const logger =
        owner.options.logger != nullptr ? owner.options.logger : &owner.own_logger;
    reporter = std::make_unique<ui::frame::ViewTransitionReporter>(logger);
    gpu = std::move(renderer);
    frame_index = 0;
}

void WindowHost::Impl::ViewTransition::drain_captures(double deadline) {
    for (auto& list : captures) {
        while (list != nullptr && !list->is_complete() && hal::steady_now_seconds() < deadline) {
            (void)list->wait(detail::kPollSliceMs);
        }
    }
    captures.clear();
}

// Destroys the renderer's targets at once, so the caller has drained the GPU first
// (`release_in_flight`) or the device generation is lost.
void WindowHost::Impl::ViewTransition::release() {
    if (gpu != nullptr && owner.host != nullptr) {
        animation::ViewTransitionController& controller = owner.host->view_transitions();
        if (controller.state() == animation::ViewTransitionState::Composing) {
            // A device generation change or swapchain recreation skips a running transition; its
            // completions resolve at the next tick boundary, like any other skip.
            controller.abort(animation::ViewTransitionSkipReason::Capture);
            owner.host->tick_view_transition_hidden();
            if (reporter != nullptr) {
                (void)reporter->observe(controller, owner.stats.frames);
            }
        }
    }
    gpu.reset();
    reporter.reset();
    captures.clear();
    frame_index = 0;
}

HostFrame WindowHost::Impl::ViewTransition::begin_host_frame(WindowHost::Impl& owner, double dt,
                                                             double alpha) {
    ViewTransition* const self = owner.view_transition.get();
    if (self == nullptr || self->gpu == nullptr) {
        return owner.host->begin_frame(dt, alpha);
    }
    hal::WindowMetrics metrics{};
    bool visible = !owner.paused() && !owner.hidden_by_app_;
    if (owner.window != nullptr) {
        metrics = owner.window->metrics();
        // Occluded, minimized and hidden windows skip rather than pause, whatever the pause policy
        // says: a resumed window must never show a stale old image (section 8).
        visible = visible && !metrics.occluded && !metrics.minimized &&
                  metrics.physical_width > 0 && metrics.physical_height > 0;
    }
    owner.host->set_view_transition_window(visible, self->has_pointer, self->pointer_x,
                                           self->pointer_y);
    owner.host->set_view_transition_capture_busy(self->captures_pending());
    // A slow frame (the first paint of the new page) must not eat the animation: while a
    // transition runs, advance at most one 30 Hz step, so a hitch delays it instead of jumping it.
    if (self->needs_frames()) {
        dt = std::min(dt, 1.0 / 30.0);
    }
    ViewTransitionGpu& gpu = *self->gpu;
    gpu.set_clear_color(
        detail::frame_clear_color(owner.translucent_presentation, owner.host->canvas_color()));
    // The compositor refuses images that are not exactly the frame target's size, and the frame
    // target is the swapchain extent. That is larger than the window when the backend presents an
    // oversized swapchain 1:1 from its top-left corner (vulkan_present_scaling.hpp), so the window
    // size is only the fallback; sizing from it skipped every transition with reason=capture there.
    rhi::Extent2D target_extent{metrics.physical_width, metrics.physical_height};
    if (owner.swapchain != nullptr) {
        target_extent = owner.swapchain->extent();
    }
    gpu.set_target_extent(target_extent.width, target_extent.height);
    const detail::TextStack* const text = owner.text();
    gpu.set_paint_context(text != nullptr ? text->paint_metrics.get() : nullptr, owner.device_scale,
                          owner.lcd_pipeline() != nullptr &&
                              owner.aa_policy.text_mode == ui::scale::TextAaMode::LcdWhenEligible);
    // The pool rotates once per host frame, only while there is something to retire or capture.
    const animation::ViewTransitionController& controller = owner.host->view_transitions();
    if (controller.state() != animation::ViewTransitionState::Idle || controller.has_pending() ||
        gpu.pool_stats().bytes != 0) {
        // The retire clock counts frames actually submitted, not host ticks: a tick that is
        // skipped (slots busy, nothing due) submits nothing, and counting it let a target be freed
        // while the GPU still read it (device lost under rapid retriggering). It also stands still
        // while a capture list is on the GPU, which no frame fence covers.
        if (!self->captures_pending()) {
            gpu.begin_frame(self->frame_index + 1);
        }
    }
    const HostFrame frame = owner.host->begin_frame(dt, alpha);
    if (self->reporter != nullptr) {
        (void)self->reporter->observe(controller, owner.stats.frames);
    }
    if (owner.loop != nullptr &&
        (controller.needs_tick() || controller.has_pending_resolutions())) {
        owner.loop->mark_render_dirty();
    }
    return frame;
}

void WindowHost::Impl::ViewTransition::tick_hidden() {
    if (owner.host == nullptr || !due()) {
        return;
    }
    owner.host->tick_view_transition_hidden();
    if (reporter != nullptr) {
        (void)reporter->observe(owner.host->view_transitions(), owner.stats.frames);
    }
}

bool WindowHost::Impl::ViewTransition::due() const noexcept {
    if (owner.host == nullptr) {
        return false;
    }
    const animation::ViewTransitionController& controller = owner.host->view_transitions();
    return controller.needs_tick() || controller.has_pending_resolutions() ||
           controller.has_pending();
}

bool WindowHost::Impl::ViewTransition::composing() const noexcept {
    return gpu != nullptr && owner.host != nullptr &&
           owner.host->view_transitions().state() == animation::ViewTransitionState::Composing;
}

bool WindowHost::Impl::ViewTransition::needs_frames() const noexcept {
    return owner.host != nullptr && owner.host->view_transitions().needs_tick();
}

void WindowHost::Impl::ViewTransition::abort_capture() {
    if (owner.host == nullptr) {
        return;
    }
    owner.host->view_transitions().abort(animation::ViewTransitionSkipReason::Capture);
    owner.host->request_full_repaint();
}

bool WindowHost::Impl::ViewTransition::captures_pending() const {
    for (const auto& list : captures) {
        if (list != nullptr && !list->is_complete()) {
            return true;
        }
    }
    return false;
}

void WindowHost::Impl::ViewTransition::flush_captures() {
    ++frame_index; // this host frame is being submitted
    if (gpu != nullptr && gpu->has_pending_commands()) {
        std::unique_ptr<rhi::CommandList> list = gpu->take_pending_commands();
        list->submit_async();
        captures.push_back(std::move(list));
    }
    // Lists complete in submission order on one queue; retire the finished prefix.
    std::size_t done = 0;
    while (done < captures.size() && captures[done]->is_complete()) {
        ++done;
    }
    captures.erase(captures.begin(), captures.begin() + static_cast<std::ptrdiff_t>(done));
    if (gpu != nullptr && captures.empty()) {
        gpu->note_captures_idle();
    }
}

bool WindowHost::Impl::ViewTransition::covers_window() {
    return composing() && gpu->covers_destination();
}

bool WindowHost::Impl::ViewTransition::compose(rhi::CommandList& commands,
                                               const rhi::RenderTarget& target,
                                               const rhi::RenderTargetDesc& desc, bool painted) {
    if (!composing()) {
        return false;
    }
    if (!gpu->compose(commands, target, desc, painted)) {
        // compose() aborts the controller itself when the compositor refused; a plain false (a
        // multisampled target, no images) leaves it composing, so end it here.
        if (owner.host->view_transitions().state() == animation::ViewTransitionState::Composing) {
            abort_capture();
        }
        return false;
    }
    return true;
}

void WindowHost::Impl::ViewTransition::trim() {
    if (gpu == nullptr || owner.host == nullptr) {
        return;
    }
    if (owner.host->view_transitions().needs_tick() || gpu->pool_stats().bytes == 0 ||
        captures_pending()) {
        return;
    }
    for (const auto& list : owner.in_flight) {
        if (list != nullptr && !list->is_complete()) {
            return;
        }
    }
    captures.clear();
    gpu->note_captures_idle();
    gpu->trim(true);
}

void WindowHost::Impl::ViewTransition::start(std::function<void()> update,
                                             const animation::ViewTransitionSpec& spec) {
    if (owner.owner == nullptr || gpu == nullptr || owner.host == nullptr) {
        // No renderer (no device, a device being rebuilt): the state change still happens, once.
        if (update) {
            update();
        }
        return;
    }
    (void)owner.owner->start_view_transition(std::move(update), spec);
}

animation::ViewTransitionHandle
WindowHost::start_view_transition(std::function<void()> update,
                                  const animation::ViewTransitionSpec& spec) {
    if (impl_ == nullptr || impl_->view_transition == nullptr ||
        impl_->view_transition->gpu == nullptr || impl_->host == nullptr) {
        return {};
    }
    // Both optional programs are pre-warmed after the first frame (ADR-145), so the renderer picks
    // them up here, while no transition runs. A transition started earlier degrades instead of
    // waiting: a circle to a cross-fade, shared elements to fading with the root.
    if (impl_->host->view_transitions().state() == animation::ViewTransitionState::Idle) {
        impl_->view_transition->gpu->set_pipelines(impl_->group->view_transition_pipeline(),
                                                   impl_->group->shared_element_pipeline());
    }
    animation::ViewTransitionHandle handle =
        impl_->host->start_view_transition(std::move(update), spec);
    if (impl_->loop != nullptr) {
        impl_->loop->mark_render_dirty();
    }
    return handle;
}

} // namespace tessera::app
