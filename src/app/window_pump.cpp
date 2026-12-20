// SPDX-License-Identifier: MIT
//
// The host-driven loop seam (issue #1852): an app that owns its event loop (ASIO io_context, a game
// loop, a host toolkit) pumps the platform itself and asks the window driver for one bounded
// iteration at a time. `run()` stays a loop of the same bounded iteration; this file only adds the
// iteration and the two queries a host loop needs to wait correctly. Nothing here allocates, waits
// on the GPU, or takes a second driver: a host-driven host is an alternative to `run()`, not a
// nested one.

#include "tessera/hal/platform.hpp"
#include "tessera/ui/scene/node.hpp"
#include "window_impl.hpp"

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
    return impl.pump_once(true);
}

hal::WakeHandle WindowHost::wake_handle() const {
    if (impl_ == nullptr || impl_->group == nullptr) {
        return hal::WakeHandle{};
    }
    const hal::Platform* platform = impl_->group->platform();
    return platform != nullptr ? platform->wake_handle() : hal::WakeHandle{};
}

} // namespace tessera::app
