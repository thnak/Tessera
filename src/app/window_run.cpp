// SPDX-License-Identifier: MIT
//
// The window driver's blocking run loop (issue #228): the paced loop that parks on the pacer
// deadline, services device loss, and presents only when the scene is dirty. Split out of
// `window.cpp` when the multi-window refactor pushed that file past its size budget.
//
// The loop itself is the group's (`WindowDevice::loop()`), not this window's: one tick drives every
// window in the group, and this function is the per-window half that decides whether *this* window
// paints. That split is what lets two windows share a device and a pacer without sharing a scene.

#include "tessera/app/frame_guard.hpp"
#include "tessera/app/idle_policy.hpp"
#include "tessera/app/recovery_policy.hpp"
#include "tessera/hal/timer/steady_time.hpp"
#include "tessera/hal/window_wait.hpp"
#include "window_impl.hpp"
#include "window_view_transition.hpp"

#include <algorithm>
#include <cstdint>

namespace tessera::app {

namespace hal = tessera::hal;
namespace rhi = tessera::rendering::rhi;

// Parks on the bounded platform wait for at most `seconds` (already clamped by the caller), or
// indefinitely when the caller passes infinity and the backend supports it (see
// `Window::supports_infinite_wait`): the settled park with no deadline is then one unbounded
// platform wait, so a settled app costs zero wakes until a real event arrives. Backends without
// a real unbounded wait keep the idle clamp, so the park degrades to waking (at most) four
// times a second - the pre-slice behaviour - rather than stranding a wake. Returns as soon as
// the window has an event and never sleeps past a finite deadline: the HAL wait slices at 50 ms
// and re-checks. A zero budget still pumps the message queue without sleeping so a close queued
// during a long idle is never missed.
void WindowHost::Impl::idle(double seconds) {
    if (std::isinf(seconds)) {
        if (window->supports_infinite_wait()) {
            (void)hal::wait_for_events_until(*window, std::numeric_limits<double>::infinity());
            return;
        }
        seconds = kMaxIdleWaitSeconds;
    }
    if (!(seconds > 0.0)) {
        (void)window->wait_for_events(0.0);
        return;
    }
    (void)hal::wait_for_events_until(*window, hal::steady_now_seconds() + seconds);
}

void WindowHost::Impl::release_in_flight(double budget_seconds) {
    if (device != nullptr && device->status() == rhi::DeviceStatus::Lost) {
        // A lost device never signals its fences, so polling would spin the UI thread for the whole
        // budget. The generation is closed out instead: the RHI reclaims the command resources with
        // the device, and every list from before the loss is unusable anyway.
        for (auto& commands : in_flight) {
            commands.reset();
        }
        return;
    }
    const double budget = budget_seconds > 0.0 ? budget_seconds : 0.0;
    const double deadline = hal::steady_now_seconds() + budget;
    for (auto& commands : in_flight) {
        while (commands != nullptr && !commands->is_complete() &&
               hal::steady_now_seconds() < deadline) {
            (void)commands->wait(detail::kPollSliceMs);
        }
        commands.reset();
    }
}

// Recreates the swapchain at the window's current physical size. OutOfDate means the surface
// changed size; resize(extent()) would be the documented no-op and never clear the error.
void WindowHost::Impl::recreate_swapchain() {
    if (swapchain == nullptr) {
        return;
    }
    const hal::WindowMetrics current = window->metrics();
    swapchain->resize({current.physical_width, current.physical_height});
}

WindowFrameStats WindowHost::Impl::run(std::uint32_t max_frames) {
    stats = {};
    present_times.reset();
    if (!available) {
        return stats;
    }
    stats.available = true;
    stats.device_state = WindowDeviceState::Ready;
    // The platform's resolved backdrop is creation-time state, not a per-frame query.
    const hal::WindowMetrics window_metrics = window->metrics();
    stats.backdrop = window_metrics.backdrop;
    stats.transparent = window_metrics.transparent;
    const bool force_frames = max_frames > 0;
    // A previous run detached the queue so a platform event could not outlive its pump, so a second
    // run() reattaches it on entry instead of leaving the window deaf forever.
    window->set_input_queue(&pump.queue());
    pacer->reset();
    // The attempt budget bounds one loop invocation: a caller that retries run() after a give-up
    // starts a fresh bounded recovery sequence (app/recovery_policy.hpp).
    RecoveryPolicy recovery_policy;

    bool closed = false;
    // The OS's modal resize loop stops this loop for as long as an edge is being dragged; the
    // platform calls back per size change so the content follows the frame. Removed on every exit
    // path below (the guard), because the callback captures this.
    window->set_live_frame_callback([this]() { live_resize_frame(); });
    struct LiveFrameGuard {
        hal::Window* window;
        ~LiveFrameGuard() {
            window->set_live_frame_callback({});
        }
    } live_frame_guard{window.get()};
    last_tick_seconds_ = hal::steady_now_seconds();
    // A frame that keeps failing (a device that never recovers, a swapchain that never yields an
    // image) stops the run instead of spinning (ADR-021). Backpressure is bounded separately: a
    // busy in-flight slot is expected under load (see FrameResult::Busy below).
    FrameFailureGuard failures;
    BusyRetryBudget busy;
    std::array<hal::WindowEvent, detail::kMaxWindowEvents> events{};
    // Startup is a frame cause: the scene has no dirty flags until the first layout.
    loop->mark_render_dirty();

    while (!closed) {
        const std::size_t event_count = window->poll_events(events);
        for (std::size_t index = 0; index < event_count; ++index) {
            closed = handle_window_event(events[index]) || closed;
        }
        if (closed) {
            break;
        }
        poll_gpu_allocation_failure();

        pump_input();
        if (force_frames && stats.frames < max_frames) {
            loop->mark_render_dirty();
        }

        // A paused window (occluded, minimized or hidden by the platform) produces no frame: no
        // acquire, submit or present and no style/layout/paint or animation tick. The loop keeps
        // pumping events and input and parks on the same bounded platform wait, so a close, a
        // resize/metrics change or a restore wakes it. The pause wins over the forced-frame path:
        // run(max_frames) waits for the window to become visible again or to close.
        if (paused()) {
            ++stats.paused_iterations;
            // Drop the paused wall time so the first frame after resume gets a normal dt instead
            // of the whole pause duration.
            last_tick_seconds_ = hal::steady_now_seconds();
            if (view_transition != nullptr && view_transition->due()) {
                view_transition->tick(view_transition->clock_or_last(), /*visible=*/false);
            }
            // A paused window does not tick the caret, so its flip must not join the park: a
            // pending flip whose deadline already passed would ask for no park and spin.
            idle(idle_wait_settled_seconds(pacer->ready(last_tick_seconds_),
                                           loop->next_timer_wait_seconds(), runtime::kNoDeadline,
                                           group->activity_registry().has_active()));
            continue;
        }

        // After the pause guard and before the frame decision: a paused window never ticks the
        // caret (pause wins over the blink), and a flip requests exactly one frame for this
        // iteration.
        tick_caret();
        tick_text_scale();

        const runtime::RuntimeTick tick = loop->tick();
        if (tick.device_blocked || tick.device_failed) {
            // No presents while the device is lost: release once, let the runtime's bounded attempt
            // run, and park on the platform wait between attempts (never a spin).
            if (!service_device_loss(tick, recovery_policy, failures)) {
                break;
            }
            continue;
        }
        if (tick.device_recovered) {
            if (!service_recovery(recovery_policy, failures)) {
                break;
            }
            continue;
        }
        if (!tick.should_render) {
            // Settled scene: do not begin a host frame at all, so no style, layout or paint work
            // runs. Park until the next scheduled present or a wake source. Accessibility still
            // gets its turn: the controller only builds when dirty, so a settled window does no
            // snapshot work here either, while an accessibility-only change (a focus/resize mark)
            // cannot be stranded behind a frame that never happens.
            tick_accessibility();
            // Deferred branch builds (`mount="idle"`): one unit per turn, then back to the top of
            // the loop so input that arrived meanwhile is handled before the next unit.
            if (scheduler != nullptr && scheduler->run_idle()) {
                continue;
            }
            ++stats.idle_waits;
            trim_idle_offscreen(hal::steady_now_seconds());
            trim_idle_heap(hal::steady_now_seconds());
            // An in-flight scale step keeps the loop ticking (see `tick_text_scale`): join it as
            // a zero wait so the poll above keeps draining the worker's completion instead of
            // parking through the landing. The caret flip joins as its real deadline; with
            // nothing due this reduces to the timer/pacer budget.
            const double scale_wait = scale_step_pending() ? 0.0 : runtime::kNoDeadline;
            const double caret_wait = caret_wait_seconds();
            const double prompt_wait = scale_wait < caret_wait ? scale_wait : caret_wait;
            idle(idle_wait_settled_seconds(pacer->ready(hal::steady_now_seconds()),
                                           loop->next_timer_wait_seconds(), prompt_wait,
                                           group->activity_registry().has_active()));
            continue;
        }

        // A frame the runtime wants still respects the present-rate cap: idle to the pacer deadline
        // instead of rendering early and sleeping a fixed amount afterwards.
        const double now = hal::steady_now_seconds();
        const runtime::PaceDecision pace = pacer->ready(now);
        if (!pace.render_now) {
            ++stats.idle_waits;
            idle(pacer_wait_seconds(pace));
            continue;
        }

        const double dt = now - last_tick_seconds_;
        last_tick_seconds_ = now;
        heap_trim_policy.note_busy(now);
        if (view_transition != nullptr && view_transition->due()) {
            view_transition->tick(view_transition->now_seconds(dt), !paused());
        }
        const HostFrame frame = host->begin_frame(dt, tick.alpha);
        apply_initial_auto_focus();
        tick_accessibility(&frame.tick);
        const bool has_damage = !frame.render.redraw_plan.scissors.empty();
        if (!should_present(frame.frame_due, has_damage, force_frames)) {
            // A wake that changed nothing: clear the dirt the tick collected so it cannot stay
            // latched into a phantom render request, then idle without painting. The forced CI path
            // is the only caller allowed to paint an unchanged scene.
            host->end_frame();
            loop->clear_render_dirty();
            if (view_transition != nullptr && view_transition->needs_frames()) {
                loop->mark_render_dirty();
            }
            ++stats.idle_waits;
            const double scale_wait = scale_step_pending() ? 0.0 : runtime::kNoDeadline;
            const double caret_wait = caret_wait_seconds();
            const double prompt_wait = scale_wait < caret_wait ? scale_wait : caret_wait;
            idle(idle_wait_settled_seconds(pacer->ready(hal::steady_now_seconds()),
                                           loop->next_timer_wait_seconds(), prompt_wait,
                                           group->activity_registry().has_active()));
            continue;
        }

        overlay_scissors = frame.render.redraw_plan.scissors.size();
        const FrameResult outcome = render_and_present(frame.render.full_redraw);
        poll_gpu_allocation_failure();
        if (outcome != FrameResult::Presented) {
            ++stats.idle_waits;
            if (charge_frame_attempt(outcome, failures, busy) == FrameRetry::Stop) {
                break;
            }
            // Retry on the bounded backoff: a busy slot frees on any GPU completion, a skipped one
            // on the next acquire.
            idle(kFrameRetryWaitSeconds);
            continue;
        }
        failures.succeeded();
        busy.succeeded();
        pacer->present(hal::steady_now_seconds());
        present_times.on_present(hal::steady_now_seconds());
        // Adaptive quality (docs/design/performance.md section 6): the one frame observation, fed
        // from the GPU interval of the most recent completed submission when the device's
        // timestamp probe reported it usable, else from this frame's CPU cost through present. A
        // skipped attempt returned above and is not an observation.
        (void)observe_frame_time((hal::steady_now_seconds() - now) * 1000.0);
        apply_present_cap(hal::steady_now_seconds());
        host->end_frame();
        loop->clear_render_dirty();
        if (view_transition != nullptr && view_transition->needs_frames()) {
            loop->mark_render_dirty();
        }
        settle_stale_present();
        if (force_frames && stats.frames >= max_frames) {
            break;
        }
        // Park until the next present is due (a zero budget only pumps the event queue when the
        // pacer is uncapped, so a continuous loop never spins on a timer). This park is
        // deliberately NOT activity-shortened: it is the present cadence of a frame that just
        // presented, bounded by the pacer deadline the held work itself is pacing against. The
        // activity guard shortens the *idle* parks above (settled scene, paused window, no-damage
        // wake), where a suspend would strand held work with nothing pending; after a present the
        // loop re-checks at the next deadline anyway, at most one frame interval away
        // (idle_policy.hpp).
        idle(pacer_wait_seconds(pacer->ready(hal::steady_now_seconds())));
    }

    window->set_input_queue(nullptr);
    release_in_flight(detail::kDrainBudgetSeconds);
    // Sampled after the drain, once per run: two syscalls, never on the frame path. Before the
    // swapchain is torn down, so the numbers are the steady state a user sees in Task Manager.
    stats.process_memory = diagnostics::sample_process_memory();
    stats.frame_times = present_times.summarize(kBenchWarmupFrames);
    if (device != nullptr) {
        const rhi::DeviceMemoryStats gpu = device->memory_statistics();
        stats.gpu_memory.buffer_bytes = gpu.buffer_bytes;
        stats.gpu_memory.image_bytes = gpu.image_bytes;
        stats.gpu_memory.block_bytes = gpu.block_bytes;
        stats.gpu_memory.allocation_bytes = gpu.allocation_bytes;
        for (std::size_t i = 0;
             i < gpu.categories.size() && i < diagnostics::kGpuMemoryCategoryCount; ++i) {
            stats.gpu_memory.category_bytes[i] = gpu.categories[i].live_bytes;
            stats.gpu_memory.category_peak_bytes[i] = gpu.categories[i].peak_bytes;
        }
        stats.gpu_memory.heap_count = std::min<std::uint32_t>(
            gpu.heaps.count, static_cast<std::uint32_t>(diagnostics::kGpuHeapSlots));
        stats.gpu_memory.heap_driver_reported = gpu.heaps.driver_reported;
        for (std::size_t i = 0; i < stats.gpu_memory.heap_count; ++i) {
            stats.gpu_memory.heap_usage_bytes[i] = gpu.heaps.heaps[i].usage_bytes;
            stats.gpu_memory.heap_budget_bytes[i] = gpu.heaps.heaps[i].budget_bytes;
            stats.gpu_memory.heap_device_local[i] = gpu.heaps.heaps[i].device_local;
        }
    }
    return stats;
}

void WindowHost::set_live_resize_frames(bool enabled) {
    Impl& impl = *impl_;
    if (!impl.available || impl.window == nullptr) {
        return;
    }
    if (enabled) {
        impl.window->set_live_frame_callback([&impl]() { impl.live_resize_frame(); });
    } else {
        impl.window->set_live_frame_callback({});
    }
}

void WindowHost::Impl::live_resize_frame() {
    // Called from inside the platform's window procedure, so nothing may escape it. A failed live
    // frame is dropped and re-requested; the main loop retries once the drag ends.
    try {
        live_resize_frame_body();
    } catch (...) {
        loop->mark_render_dirty();
    }
}

void WindowHost::Impl::live_resize_frame_body() {
    if (!available) {
        return;
    }
    // Events first: a window dragged down to a zero area is paused, and the Resize that makes it
    // non-empty again is one of these events. Checking the pause before draining them left the
    // pause latched for the rest of the drag (no frame, black client area, until the button came
    // up).
    std::array<hal::WindowEvent, detail::kMaxWindowEvents> events{};
    const std::size_t event_count = window->poll_events(events);
    for (std::size_t index = 0; index < event_count; ++index) {
        // A Close during a drag is left to the main loop: it re-reads the pending flag when the
        // modal loop returns, and tearing the window down from inside its own message is not safe.
        if (events[index].type == hal::WindowEventType::Close) {
            continue;
        }
        (void)handle_window_event(events[index]);
    }
    if (paused()) {
        return;
    }
    pump_input();
    // A size change, or a previous live frame that never reached the screen, forces a frame. The
    // platform also calls this from a ~16 ms timer while the pointer holds still; then only a real
    // frame cause (animation, caret) renders, so a held static window still presents nothing.
    if (event_count > 0 || live_retry_) {
        loop->mark_render_dirty();
    }
    if (view_transition != nullptr && view_transition->needs_frames()) {
        loop->mark_render_dirty();
    }
    const runtime::RuntimeTick tick = loop->tick();
    if (!tick.should_render) {
        return;
    }
    const double now = hal::steady_now_seconds();
    // A frame at a size the swapchain does not cover recreates it; a fast drag asks for that on
    // every size message, which floods the compositor with retired swapchains (see
    // LiveRecreateBudget). Oversized images cover the whole drag, so it never gets here for them;
    // otherwise drop the frame and let the timer retry it.
    const hal::WindowMetrics size_now = window->metrics();
    const rhi::Extent2D have = swapchain != nullptr ? swapchain->extent() : rhi::Extent2D{};
    const bool extent_matches =
        swapchain != nullptr && swapchain->supports_oversized_present()
            ? size_now.physical_width <= have.width && size_now.physical_height <= have.height
            : have.width == size_now.physical_width && have.height == size_now.physical_height;
    // The budget exists because each Vulkan resize retires a swapchain that DWM frees lazily. D3D12
    // resizes the one swapchain in place (ResizeBuffers), so nothing piles up and nothing
    // throttles.
    const bool resizes_in_place = device != nullptr && device->backend() == rhi::Backend::D3D12;
    if (!extent_matches && !resizes_in_place && !live_budget_.take(now)) {
        live_retry_ = true;
        return;
    }
    const double dt = now - last_tick_seconds_;
    last_tick_seconds_ = now;
    heap_trim_policy.note_busy(now);
    if (view_transition != nullptr && view_transition->due()) {
        view_transition->tick(view_transition->now_seconds(dt), !paused());
    }
    const HostFrame frame = host->begin_frame(dt, tick.alpha);
    const FrameResult live_outcome = render_and_present(true);
    poll_gpu_allocation_failure();
    if (live_outcome != FrameResult::Presented) {
        // Busy or skipped: the platform timer retries at the next tick instead of waiting for a
        // size message that may never come while the pointer holds still.
        live_retry_ = true;
        return;
    }
    live_retry_ = false;
    pacer->present(hal::steady_now_seconds());
    host->end_frame();
    loop->clear_render_dirty();
    if (view_transition != nullptr && view_transition->needs_frames()) {
        loop->mark_render_dirty();
    }
    settle_stale_present();
}

} // namespace tessera::app
