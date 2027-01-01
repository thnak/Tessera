// SPDX-License-Identifier: MIT
//
// The host-driven loop seam (issue #1852): an app that owns its event loop (ASIO io_context, a game
// loop, a host toolkit) pumps the platform itself and asks the window driver for one bounded
// iteration at a time. `run()` stays a loop of the same bounded iteration; this file only adds the
// iteration and the two queries a host loop needs to wait correctly. Nothing here allocates, waits
// on the GPU, or takes a second driver: a host-driven host is an alternative to `run()`, not a
// nested one.

#include "tessera/app/idle_policy.hpp"
#include "tessera/hal/platform.hpp"
#include "tessera/hal/timer/steady_time.hpp"
#include "tessera/runtime/frame_pacer.hpp"
#include "tessera/ui/scene/node.hpp"
#include "window_impl.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::app {

namespace {

// A pump budget is a sleep, so a non-positive or non-finite timeout is a poll. The platform applies
// the same rule; normalising it here keeps the deadline join below well defined.
[[nodiscard]] double pump_budget(double timeout_seconds) noexcept {
    return std::isfinite(timeout_seconds) && timeout_seconds > 0.0 ? timeout_seconds : 0.0;
}

} // namespace

// One tick of input: display topology at the boundary, then the pump, the time-driven recognizers
// and the frame hook. Lives here with the rest of the pump seam rather than in the lifecycle state
// machine (window_lifecycle.cpp is at its size budget).
void WindowHost::Impl::pump_input() {
    // Display topology at this iteration's tick boundary (docs/specs/os-events-v1.md section 3): a
    // `DisplayAdded`/`DisplayRemoved`/`DisplayChanged` event from the drain above only marks the
    // list stale; it is re-read here, once per tick, never inside the platform callback. Both
    // driver paths call this immediately after their event drain, so the boundary is the same.
    (void)sync_display_topology();
    // The double-tap zoom default applies its target immediately under reduced motion; the host
    // owns the preference, so refresh it at the same tick boundary as the input.
    if (host != nullptr) {
        pump.set_reduced_motion(host->reduced_motion());
    }
    stats.input_events += static_cast<std::uint32_t>(pump.pump(root, *loop).consumed);
    // Time-driven gesture recognizers (a held long press) advance on the same steady clock the
    // platform input timestamps use, so a stationary hold fires without further input (#1328).
    pump.tick(hal::steady_now_seconds());
    notices.flush();   // `useWindowEvent` handlers run after the input, before the frame hook
    call_frame_hook(); // #1225: before the dirty check, so its commit is part of this frame
    if (root.subtree_dirty() != ui::Dirty::Clean || root.dirty() != ui::Dirty::Clean) {
        loop->mark_render_dirty();
        // Input changes focus, hover, selection and text values: the semantics snapshot is stale
        // whenever a dispatched event dirtied the scene.
        if (accessibility != nullptr) {
            accessibility->mark_dirty();
        }
    }
    // Pointer shape right after dispatch (issue #191): hover was just updated, so the cursor
    // request and the `:hover` style can never disagree; a static hover makes no platform call.
    sync_cursor();
    sync_text_input_rect();
    // A drop target in the scene is what makes the window one for the OS (cheap when unchanged).
    window->set_file_drop_enabled(pump.router().drag().has_file_targets());
}

// The group's join covers the pacer deadline, the runtime timer, behavior deadlines and held
// activity; the caret flip is per window, so a host-driven window joins it here as well. `run_tick`
// makes the same join before it parks.
double WindowHost::next_wait_seconds() {
    if (impl_ == nullptr || impl_->group == nullptr || !impl_->available) {
        return runtime::kNoDeadline;
    }
    const double group_wait = impl_->group->next_wait_seconds();
    const double caret_wait = impl_->caret_wait_seconds();
    return caret_wait < group_wait ? caret_wait : group_wait;
}

bool WindowHost::pump() {
    return run_once(0.0);
}

bool WindowHost::run_once(double timeout_seconds) {
    Impl& impl = *impl_;
    if (!impl.available || impl.window == nullptr || impl.group == nullptr) {
        return false;
    }
    // `run()` owns the platform client, the single loop tick and recovery. A host-driven loop is
    // the alternative, never a second driver beside it: a nested tick would consume the group's
    // render request and a second pump would drive the same platform twice.
    if (impl.run_state.active) {
        return false;
    }
    // A previous run() detached the queue at exit so a platform event could not outlive its pump.
    // Reattach before pumping: this iteration's platform pump may deliver the input events, and a
    // detached queue would drop them before `pump_once` gets a chance to reattach.
    impl.window->set_input_queue(&impl.pump.queue());
    // Never sleep past the next deadline the host would have had to act on: a due timer or caret
    // flip asks for a poll, not the caller's budget. The platform's pump owns the OS wait itself.
    double budget = pump_budget(timeout_seconds);
    const double deadline = next_wait_seconds();
    if (deadline < budget) {
        budget = deadline > 0.0 ? deadline : 0.0;
    }
    if (hal::Platform* platform = impl.group->platform(); platform != nullptr) {
        (void)platform->pump(budget);
    }
    // The same bounded iteration `run()` uses, including the startup frame cause, the pause guard
    // and the one-present decision. A settled scene returns false and presents nothing.
    const bool presented = impl.pump_once(true);
    impl.group->throw_if_fonts_failed();
    return presented;
}

void WindowHost::wake() noexcept {
    if (hal::Platform* const platform = impl_->group->platform(); platform != nullptr) {
        platform->wake();
    }
}

hal::WakeHandle WindowHost::wake_handle() const {
    if (impl_ == nullptr || impl_->group == nullptr) {
        return hal::WakeHandle{};
    }
    const hal::Platform* platform = impl_->group->platform();
    return platform != nullptr ? platform->wake_handle() : hal::WakeHandle{};
}

double WindowDevice::next_wait_seconds() {
    // The nearer of the two deadlines the app has: the pacer's next present and the next timer.
    // `kNoDeadline` is infinity, so the minimum picks whichever is scheduled and stays infinite
    // when neither is - which the clamp below turns into the documented park.
    const double now = hal::steady_now_seconds();
    const runtime::PaceDecision pace = pacer_.ready(now);
    // With no window there is nothing to present, so the pacer is never satisfied and would answer
    // "render now" forever: a tray app's group would spin instead of parking. Only a timer (or a
    // wake, see `set_completion_wake`) can give a window-less group work.
    // Windows holding for their fonts have no frame to pace: the load's wake ends the park.
    const bool holding = fonts_loading();
    const double pacer_wait = window_list_size_ == 0 || holding
                                  ? runtime::kNoDeadline
                                  : (pace.render_now ? 0.0 : pace.wait_seconds);
    const double timer_wait =
        loop_ != nullptr ? loop_->next_timer_wait_seconds() : runtime::kNoDeadline;
    // Behavior wake deadlines (#1890): the earliest across the group's windows joins the park too,
    // so an idle menu's hover-idle threshold wakes the group loop exactly like a timer would.
    double timer_or_behavior_wait = timer_wait;
    // A dirty visible OS-compositor layer is its own frame cause (ADR-146 landing 5 follow-up):
    // without it a settled group would park past the layer's pending present.
    bool layers_dirty = false;
    double unpresented = 0.0; // a window still paced after a frame that drew nothing
    for (std::size_t index = 0; index < window_list_size_; ++index) {
        const WindowHost* const window = windows_[index];
        if (window == nullptr) {
            continue;
        }
        double behavior_wait = window->behavior_wait_seconds();
        if (window->impl_ != nullptr) {
            if (window->impl_->scale_step_pending()) {
                behavior_wait = std::min(behavior_wait, kScaleStepPollSeconds);
            }
            unpresented = std::max(unpresented, window->impl_->run_state.unpresented_wait);
        }
        if (behavior_wait < timer_or_behavior_wait) {
            timer_or_behavior_wait = behavior_wait;
        }
        layers_dirty = layers_dirty ||
                       (window->impl_ != nullptr && window->impl_->layers.registry.wants_frame());
    }
    double wait = pacer_wait < timer_or_behavior_wait ? pacer_wait : timer_or_behavior_wait;
    if (!(wait > 0.0)) {
        // A pacer due by itself is not frame work: `render_now` stays true forever once the
        // pacer goes uncapped (or a capped one passes its deadline without another present),
        // so a settled group would spin here instead of parking. Only a timer due (its work
        // is real) or a frame the loop actually wants keeps the zero; the settled case falls
        // through to the clamp, like the single-window driver does in `idle_wait_seconds`.
        // `should_render()` is the same settled judgement the next pump will read before it
        // ticks - and taking it costs no tick, so `pump_windows_once` still owns the one it
        // hands to the windows. A dirty compositor layer is frame work too. (The group always
        // runs render-on-demand: no app-driver caller ever calls `set_continuous`, so these two
        // are the complete judgement here.)
        // The ActivityGuard poll below still applies when guards are held. A timer due still
        // asks for 0 even when settled - its callback may re-arm frame work.
        const bool window_wants_frame =
            !holding && (loop_ == nullptr || loop_->should_render() || layers_dirty);
        if (window_wants_frame && unpresented > 0.0) {
            // Nothing was drawn, so the pacer did not move: wait one interval, not zero.
            return std::min(unpresented, timer_or_behavior_wait);
        }
        if (timer_or_behavior_wait <= 0.0 || window_wants_frame) {
            return 0.0;
        }
        // The zero was the pacer's alone; the settled group parks on the timer (or the clamp
        // below), not on the stale pacer-wait that produced the zero.
        wait = timer_or_behavior_wait;
    }
    // An uncapped pacer has no future deadline and a loop with no timer has none either, so a
    // settled app would otherwise park forever. While an `ActivityGuard` is held the clamp drops
    // to the activity poll instead (app/activity_guard.hpp): "do not suspend while this runs" is
    // honoured by re-checking at the poll cadence, never by lengthening the park past a nearer
    // deadline, so the join is still the minimum. Otherwise a platform with a real unbounded wait
    // (ADR-142) parks unbounded on its process wake; backends without one keep the idle clamp.
    if (activity_registry_.has_active()) {
        return wait < kActivityPollSeconds ? wait : kActivityPollSeconds;
    }
    if (platform_ != nullptr && platform_->supports_infinite_wait()) {
        return wait;
    }
    return wait < kMaxIdleWaitSeconds ? wait : kMaxIdleWaitSeconds;
}

bool WindowDevice::run_once(double timeout_seconds) {
    if (loop_ == nullptr || platform_ == nullptr) {
        return false;
    }
    // A blocking run owns the platform client and the one loop tick: a nested iteration would
    // consume the group's render request and drive the same platform twice. Same rule as
    // `WindowHost::run_once()`, at group scope.
    if (run_mode_ != RunMode::None) {
        return false;
    }
    // Never sleep past the next deadline the group would have had to act on; the platform owns the
    // OS wait itself. `next_wait_seconds()` is a pure query, so reading it costs no tick.
    double budget = pump_budget(timeout_seconds);
    const double deadline = next_wait_seconds();
    if (deadline < budget) {
        budget = deadline > 0.0 ? deadline : 0.0;
    }
    // No client is installed outside a run, so this pump only drains the OS into the windows'
    // queues and runs the platform's registered sources. The one app iteration follows below,
    // exactly as it does for the single-window form.
    (void)platform_->pump(budget);
    return pump_windows_once() > 0;
}

bool WindowDevice::pump() {
    return run_once(0.0);
}

hal::WakeHandle WindowDevice::wake_handle() const {
    return platform_ != nullptr ? platform_->wake_handle() : hal::WakeHandle{};
}

} // namespace tessera::app
