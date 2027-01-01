// SPDX-License-Identifier: MIT
//
// The window driver's blocking run loop (issue #228, ADR-142 landing 2). The wait and OS pump
// belong to `hal::Platform`; `WindowHost::run` starts the shared `WindowDevice` platform loop and
// this window's per-iteration body is `run_tick`, called by `WindowDevice::pump_windows_once` with
// the tick the group already took. No per-window park remains.

#include "layer_frame_policy.hpp"
#include "tessera/app/frame_guard.hpp"
#include "tessera/app/idle_policy.hpp"
#include "tessera/app/recovery_policy.hpp"
#include "tessera/diagnostics/ui_thread_watchdog.hpp"
#include "tessera/hal/timer/steady_time.hpp"
#include "window_impl.hpp"
#include "window_view_transition.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>

namespace tessera::app {

namespace hal = tessera::hal;
namespace rhi = tessera::rendering::rhi;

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
    if (view_transition != nullptr) {
        view_transition->drain_captures(deadline);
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

bool WindowHost::Impl::begin_run(std::uint32_t max_frames) {
    stats = {};
    present_times.reset();
    if (!available) {
        return false;
    }
    stats.available = true;
    stats.device_state = WindowDeviceState::Ready;
    // The platform's resolved backdrop is creation-time state, not a per-frame query.
    const hal::WindowMetrics window_metrics = window->metrics();
    stats.backdrop = window_metrics.backdrop;
    stats.transparent = window_metrics.transparent;
    run_state.force_frames = max_frames > 0;
    run_state.max_frames = max_frames;
    // A previous run detached the queue so a platform event could not outlive its pump, so a second
    // run() reattaches it on entry instead of leaving the window deaf forever.
    window->set_input_queue(&pump.queue());
    pacer->reset();
    // The attempt budget bounds one loop invocation: a caller that retries run() after a give-up
    // starts a fresh bounded recovery sequence (app/recovery_policy.hpp).
    run_state.recovery = RecoveryPolicy{};
    run_state.failures = FrameFailureGuard{};
    run_state.busy = BusyRetryBudget{};
    run_state.service_retry_wait = 0.0;
    last_tick_seconds_ = hal::steady_now_seconds();
    run_state.wait_seconds = 0.0; // the first iteration runs before any wait
    run_state.finished = false;
    run_state.started = false;
    run_state.active = true;
    // Startup is a frame cause: the scene has no dirty flags until the first layout.
    loop->mark_render_dirty();
    return true;
}

void WindowHost::Impl::end_run() {
    run_state.active = false;
    run_state.finished = false;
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
}

WindowFrameStats WindowHost::Impl::run(std::uint32_t max_frames) {
    if (!begin_run(max_frames)) {
        group->throw_if_fonts_failed();
        return stats;
    }
    // The OS's modal resize loop stops the main loop while an edge is dragged; the platform calls
    // back per size change so the content follows the frame. Cleared on every exit path below.
    window->set_live_frame_callback([this]() { live_resize_frame(); });
    // A running loop presents on the display's cadence. Left to itself an animating window renders
    // as fast as the GPU allows, and what reaches the screen then moves in uneven steps. Only for
    // the length of the run: pump_once outside one stays present-when-ready.
    const runtime::FramePacerConfig outside_run{pacer->max_fps(), pacer->refresh_hz(),
                                                pacer->vrr_active()};
    if (options.refresh_hz > 0.0) {
        pacer->update({applied_present_cap_hz, options.refresh_hz, false},
                      hal::steady_now_seconds());
    }
    if (group != nullptr) {
        (void)group->run_host(*owner, max_frames);
    }
    pacer->update(outside_run, hal::steady_now_seconds());
    window->set_live_frame_callback({});
    end_run();
    group->throw_if_fonts_failed();
    return stats;
}

void WindowHost::Impl::prepare_run_tick() {
    if (run_state.active && !run_state.finished && run_state.force_frames &&
        stats.frames < run_state.max_frames) {
        loop->mark_render_dirty();
    }
}

// One iteration of a running window. Every path returns after deciding `run_state.wait_seconds`:
// the platform loop waits that budget (or wakes on an OS event) before calling the next iteration,
// so this body never sleeps. Presented frames advance the group pacer once in `pump_windows_once`.
bool WindowHost::Impl::run_tick(const runtime::RuntimeTick& tick, bool advance_pacer) {
    if (!run_state.active || run_state.finished) {
        return false;
    }
    run_state.wait_seconds = runtime::kNoDeadline;
    run_state.unpresented_wait = 0.0;
    std::array<hal::WindowEvent, detail::kMaxWindowEvents> events{};
    const std::size_t event_count = window->poll_events(events);
    bool closed = false;
    for (std::size_t index = 0; index < event_count; ++index) {
        closed = handle_window_event(events[index]) || closed;
    }
    drain_system_events();
    if (closed) {
        run_state.finished = true;
        run_state.wait_seconds = 0.0;
        return false;
    }
    poll_gpu_allocation_failure();

    pump_input();
    if (run_state.force_frames && stats.frames < run_state.max_frames) {
        loop->mark_render_dirty();
    }

    // A paused window (occluded, minimized or hidden by the platform) produces no frame.
    if (paused()) {
        ++stats.paused_iterations;
        last_tick_seconds_ = hal::steady_now_seconds();
        if (view_transition != nullptr) {
            view_transition->tick_hidden();
        }
        run_state.wait_seconds = idle_wait_settled_seconds(
            pacer->ready(last_tick_seconds_), loop->next_timer_wait_seconds(), runtime::kNoDeadline,
            group->activity_registry().has_active());
        return false;
    }

    tick_caret();
    tick_text_scale();
    // A behavior wake deadline due this iteration (#1890): tick the behaviors and paint what they
    // changed in this same iteration, whose `tick` was taken before. Waiting for the next one
    // would park until the next deadline: a video would show every second picture, one late. An
    // idle scene with no deadline pays one table read and wakes nothing.
    const bool behavior_ticked = service_behavior_deadline(caret_now_seconds());
    // Underlay/overlay hooks (ADR-146 landing 4, #1850): a hook that asks for a frame requests a
    // repaint before this iteration's decision, so it paints now. A hook that does not ask leaves
    // the settled scene idle: the idle branch below still parks with zero presents. OS-compositor
    // layers are not a UI cause: their dirty state is folded into the frame shape below.
    const bool hook_requested = poll_layer_hooks();
    const detail::LayerFramePlan frame_plan = detail::plan_layer_frame(
        tick.should_render || hook_requested || behavior_ticked, layers.registry.wants_frame());

    if (tick.device_blocked || tick.device_failed) {
        if (!service_device_loss(tick, run_state.recovery, run_state.failures)) {
            run_state.finished = true;
            run_state.wait_seconds = 0.0;
            return false;
        }
        run_state.wait_seconds = run_state.service_retry_wait;
        return false;
    }
    if (tick.device_recovered) {
        if (!service_recovery(run_state.recovery, run_state.failures)) {
            run_state.finished = true;
            run_state.wait_seconds = 0.0;
            return false;
        }
        run_state.wait_seconds = 0.0;
        return false;
    }
    // Holding the first frame for the fonts: events, input and timers ran above; nothing is laid
    // out or presented, and the park ends on the load's wake, never on the pacer.
    if (font_hold.active) {
        ++stats.idle_waits;
        last_tick_seconds_ = hal::steady_now_seconds();
        const double behavior_wait = behavior_wait_seconds(caret_now_seconds());
        const double caret_wait = caret_wait_seconds();
        run_state.wait_seconds = idle_wait_settled_seconds(
            pacer->ready(last_tick_seconds_), loop->next_timer_wait_seconds(),
            behavior_wait < caret_wait ? behavior_wait : caret_wait,
            group->activity_registry().has_active());
        return false;
    }
    if (frame_plan.shape == detail::LayerFrameShape::Idle) {
        // `tick` was taken before this iteration's input, so it cannot say what the input dirtied.
        // Parking now would hold that change until some other event woke the loop.
        if (loop->should_render()) {
            run_state.wait_seconds = 0.0;
            return false;
        }
        tick_accessibility();
        if (scheduler != nullptr && scheduler->run_idle()) {
            run_state.wait_seconds = 0.0;
            return false;
        }
        ++stats.idle_waits;
        trim_idle_offscreen(hal::steady_now_seconds());
        trim_idle_heap(hal::steady_now_seconds());
        const double scale_wait =
            scale_step_pending() ? kScaleStepPollSeconds : runtime::kNoDeadline;
        const double caret_wait = caret_wait_seconds();
        double prompt_wait = scale_wait < caret_wait ? scale_wait : caret_wait;
        const double behavior_wait = behavior_wait_seconds(caret_now_seconds());
        if (behavior_wait < prompt_wait) {
            prompt_wait = behavior_wait;
        }
        run_state.wait_seconds = idle_wait_settled_seconds(
            pacer->ready(hal::steady_now_seconds()), loop->next_timer_wait_seconds(), prompt_wait,
            group->activity_registry().has_active());
        return false;
    }

    // A layer-only frame: a visible layer changed but the UI loop asked for nothing. It shares the
    // frame pacer and idle rule, presents the dirty layers in z-order, and never acquires, paints
    // or presents the UI target, so no UI damage/redraw plan or persistent-target retention is
    // touched.
    if (frame_plan.shape == detail::LayerFrameShape::LayerOnly) {
        const double now = hal::steady_now_seconds();
        const runtime::PaceDecision pace = pacer->ready(now);
        if (!pace.render_now) {
            ++stats.idle_waits;
            run_state.wait_seconds = pacer_wait_seconds(pace);
            return false;
        }
        const bool presented = detail::present_layer_only_step(
            layers.registry, frame_graph.diagnostics_mutable(), stats, *pacer, advance_pacer, now);
        run_state.wait_seconds = pacer_wait_seconds(pacer->ready(hal::steady_now_seconds()));
        return presented;
    }

    const double now = hal::steady_now_seconds();
    const runtime::PaceDecision pace = pacer->ready(now);
    if (!pace.render_now) {
        // `tick` consumed the request that asked for this frame; keep it for the deadline.
        loop->request_frame();
        ++stats.idle_waits;
        run_state.wait_seconds = pacer_wait_seconds(pace);
        return false;
    }

    const double dt = now - last_tick_seconds_;
    last_tick_seconds_ = now;
    heap_trim_policy.note_busy(now);
    if (!behavior_ticked) {
        call_frame_tick_hook(caret_now_seconds());
    }
    const HostFrame frame = ViewTransition::begin_host_frame(*this, dt, tick.alpha);
    apply_initial_auto_focus();
    tick_accessibility(&frame.tick);
    const bool has_damage = !frame.render.redraw_plan.scissors.empty();
    if (!should_present(frame.frame_due, has_damage, run_state.force_frames)) {
        host->end_frame();
        loop->clear_render_dirty();
        if (loop->should_render()) {
            run_state.unpresented_wait = unpresented_wait_seconds(pacer->interval_seconds());
        }
        if (view_transition != nullptr && view_transition->needs_frames()) {
            loop->mark_render_dirty();
        }
        // The UI had nothing to present but a layer changed: present only the layer. The UI target
        // was neither painted nor presented, so this is a layer-only frame on the same pacer.
        if (frame_plan.present_layers &&
            detail::present_layer_only_step(layers.registry, frame_graph.diagnostics_mutable(),
                                            stats, *pacer, advance_pacer,
                                            hal::steady_now_seconds())) {
            run_state.wait_seconds = pacer_wait_seconds(pacer->ready(hal::steady_now_seconds()));
            return true;
        }
        ++stats.idle_waits;
        const double scale_wait =
            scale_step_pending() ? kScaleStepPollSeconds : runtime::kNoDeadline;
        const double caret_wait = caret_wait_seconds();
        double prompt_wait = scale_wait < caret_wait ? scale_wait : caret_wait;
        const double behavior_wait = behavior_wait_seconds(caret_now_seconds());
        if (behavior_wait < prompt_wait) {
            prompt_wait = behavior_wait;
        }
        run_state.wait_seconds = idle_wait_settled_seconds(
            pacer->ready(hal::steady_now_seconds()), loop->next_timer_wait_seconds(), prompt_wait,
            group->activity_registry().has_active());
        // A frame already asked for again (a delayed animation, a late size observation) is paced:
        // without a wait it would spin, and with an endless park it would stay undrawn.
        if (run_state.unpresented_wait > 0.0) {
            run_state.wait_seconds = std::min(run_state.wait_seconds, run_state.unpresented_wait);
        }
        return false;
    }

    overlay_scissors = frame.render.redraw_plan.scissors.size();
    const FrameResult outcome = render_and_present(frame.render.full_redraw);
    poll_gpu_allocation_failure();
    if (outcome != FrameResult::Presented) {
        ++stats.idle_waits;
        if (charge_frame_attempt(outcome, run_state.failures, run_state.busy) == FrameRetry::Stop) {
            run_state.finished = true;
            run_state.wait_seconds = 0.0;
            return false;
        }
        run_state.wait_seconds = kFrameRetryWaitSeconds;
        return false;
    }
    run_state.failures.succeeded();
    run_state.busy.succeeded();
    if (advance_pacer) {
        pacer->present(hal::steady_now_seconds());
    }
    present_times.on_present(hal::steady_now_seconds());
    (void)observe_frame_time((hal::steady_now_seconds() - now) * 1000.0);
    apply_present_cap(hal::steady_now_seconds());
    host->end_frame();
    loop->clear_render_dirty();
    if (view_transition != nullptr && view_transition->needs_frames()) {
        loop->mark_render_dirty();
    }
    settle_stale_present();
    if (run_state.force_frames && stats.frames >= run_state.max_frames) {
        run_state.finished = true;
        run_state.wait_seconds = 0.0;
        return true;
    }
    run_state.wait_seconds = pacer_wait_seconds(pacer->ready(hal::steady_now_seconds()));
    return true;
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
    // The Windows modal drag loop calls this from outside the normal tick on some paths (#1859).
    const diagnostics::UiThreadWatchdog::TickScope heartbeat(*group->ui_thread_watchdog());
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
    std::array<hal::WindowEvent, detail::kMaxWindowEvents> events{};
    const std::size_t event_count = window->poll_events(events);
    for (std::size_t index = 0; index < event_count; ++index) {
        if (events[index].type == hal::WindowEventType::Close) {
            continue;
        }
        (void)handle_window_event(events[index]);
    }
    drain_system_events();
    if (paused()) {
        return;
    }
    pump_input();
    if (font_hold.active) {
        group->pump_async_completions();
        return;
    }
    if (event_count > 0 || live_retry_) {
        loop->mark_render_dirty();
    }
    if (view_transition != nullptr && view_transition->needs_frames()) {
        loop->mark_render_dirty();
    }
    // Live-resize frames are not ticked through `run_tick`, so service a due behavior deadline
    // here before the loop decides whether this iteration renders (#1890).
    const bool behavior_ticked = service_behavior_deadline(caret_now_seconds());
    const runtime::RuntimeTick tick = loop->tick();
    group->pump_async_completions();
    if (!tick.should_render) {
        return;
    }
    const double now = hal::steady_now_seconds();
    const hal::WindowMetrics size_now = window->metrics();
    const rhi::Extent2D have = swapchain != nullptr ? swapchain->extent() : rhi::Extent2D{};
    const bool extent_matches =
        swapchain != nullptr && swapchain->supports_oversized_present()
            ? size_now.physical_width <= have.width && size_now.physical_height <= have.height
            : have.width == size_now.physical_width && have.height == size_now.physical_height;
    // D3D11 and D3D12 resize the swapchain in place (no queue idle to budget).
    const bool resizes_in_place = device != nullptr && (device->backend() == rhi::Backend::D3D12 ||
                                                        device->backend() == rhi::Backend::D3D11);
    if (!extent_matches && !resizes_in_place && !live_budget_.take(now)) {
        live_retry_ = true;
        return;
    }
    const double dt = now - last_tick_seconds_;
    last_tick_seconds_ = now;
    heap_trim_policy.note_busy(now);
    if (!behavior_ticked) {
        call_frame_tick_hook(caret_now_seconds());
    }
    const HostFrame frame = ViewTransition::begin_host_frame(*this, dt, tick.alpha);
    const FrameResult live_outcome = render_and_present(true);
    poll_gpu_allocation_failure();
    if (live_outcome != FrameResult::Presented) {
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
