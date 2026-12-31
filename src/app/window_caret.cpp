// SPDX-License-Identifier: MIT

// The host-owned caret blink (docs/specs/text-editing-v1.md section 12), split out of
// window_lifecycle.cpp when the per-frame behavior tick pushed that file past its 500-line cap.

#include "window_impl.hpp"

#include <cmath>
#include <limits>

namespace tessera::app {

// Host-owned caret blink (docs/specs/text-editing-v1.md section 12). The blink is the driver's, not
// paint's: every iteration of run() and pump_once() advances it once, against the configured clock,
// after the pause guard. An inactive blink is never ticked, so an unfocused field costs no frame
// request and no GPU work; a paused window never ticks either (the pause wins over the blink).
void WindowHost::Impl::tick_caret() {
    // Re-point at the app's current field before anything reads it: focus may have moved to another
    // field this iteration, and the policy below and the push must agree on the target (issue
    // #1273).
    refresh_caret_target();
    // The app's policy first: only it knows whether a text field is focused and editable. Asking
    // every iteration is what makes the caret appear when a field takes focus and disappear when it
    // loses it. A null callback keeps the old behaviour (the app drives `set_caret_active` itself).
    if (options.caret_active != nullptr) {
        set_caret_active(options.caret_active(options.caret_active_user));
    }
    if (!caret.active()) {
        // Still publish: a field that just lost focus must stop painting a caret, and the
        // decoration is the only thing paint reads. `publish_decoration` is a no-op when nothing
        // changed, so this costs a comparison per iteration, not a dirty mark.
        sync_caret_target();
        return;
    }
    if (!caret.tick(caret_now_seconds())) {
        sync_caret_target();
        return;
    }
    ++stats.caret_blinks;
    // One frame per flip. A caret target's publish below dirties the field, so the plan covers it
    // (ADR-083 follow-up 11); an app that paints from caret_visible() needs the whole target.
    loop->mark_render_dirty();
    if (caret_target == nullptr) {
        host->request_full_repaint();
    }
    sync_caret_target();
}

// Pushes the blink result into the app's text runtime, which is what makes the caret actually
// blink: the decoration is what paint reads, and the runtime publishes `blink_phase` from the value
// the driver last pushed. Without this the host's state machine would run and paint would still
// draw a solid caret.
void WindowHost::Impl::sync_caret_target() {
    if (caret_target == nullptr) {
        return;
    }
    caret_target->set_caret_blink_visible(caret.caret_visible());
    caret_target->publish_decoration();
}
// The per-iteration target policy: the app answers which field should blink (the same walk that
// answers `caret_active`). Republishing the outgoing field is the app's job when it changes focus;
// this only records the new target so `sync_caret_target` pushes the current phase into the right
// decoration.
void WindowHost::Impl::refresh_caret_target() {
    if (options.caret_target_fn != nullptr) {
        caret_target = options.caret_target_fn(options.caret_target_user);
    } else if (options.caret_active == nullptr && options.caret_target == nullptr) {
        follow_focused_field();
    }
}

// The default policy (#1238): the blink follows the router's focused field, so an app wires no
// caret. It acts only on a field it found itself, which leaves an app that drives
// `set_caret_active` with no field alone.
void WindowHost::Impl::follow_focused_field() {
    const ui::Node* const focused = pump.router().focus_manager().focused();
    auto* runtime = focused != nullptr
                        ? static_cast<ui::text::TextInputRuntime*>(focused->text_runtime())
                        : nullptr;
    if (runtime != nullptr && !runtime->controller().caret_blink_active(true)) {
        runtime = nullptr; // read-only, or a live selection
    }
    if (runtime != nullptr) {
        caret_target = runtime;
        set_caret_active(true);
    } else if (caret_target != nullptr) {
        caret_target = nullptr; // the field may be gone: publish nothing through it
        set_caret_active(false);
    }
}
void WindowHost::Impl::set_caret_active(bool active) {
    const bool changed = caret.set_active(active, caret_now_seconds());
    if (!changed || host == nullptr || !available) {
        // Deactivating hides the caret (caret_visible() reads false immediately) and requests
        // nothing: the field that lost focus is the one that repaints its own focus state, and an
        // inactive blink stays idle across any number of clock advances.
        return;
    }
    // Showing the caret is a visible change: request the frame that paints it.
    loop->mark_render_dirty();
    if (active && caret_target == nullptr) { // a target's publish damages the field itself
        host->request_full_repaint();
    }
    // The decoration carries the phase, so a policy change has to reach it as well: activating
    // shows the caret immediately, deactivating hides it immediately.
    sync_caret_target();
}

// The per-frame behavior hook (#1376), beside the caret: both are called once per frame from the
// same place in window_lifecycle.cpp.
void WindowHost::set_frame_tick_hook(FrameTickHook hook, void* user) {
    impl_->frame_tick_hook = {hook, user};
}

void WindowHost::Impl::call_frame_tick_hook(double now_s) {
    if (frame_tick_hook.first != nullptr) {
        frame_tick_hook.first(frame_tick_hook.second, now_s);
    }
}

// The behavior wake deadline (#1890): the host parks for the nearer of it and the other prompt
// wakes, and ticks the frame hook on the due edge so the behavior's changed output can land in the
// next frame. A behavior with no deadline arms none, so a settled scene parks exactly as before.
void WindowHost::set_behavior_deadline_hook(BehaviorDeadlineHook hook, void* user) {
    impl_->behavior_deadline_hook = {hook, user};
}

double WindowHost::behavior_wait_seconds() const {
    return impl_ != nullptr ? impl_->behavior_wait_seconds(impl_->caret_now_seconds())
                            : std::numeric_limits<double>::infinity();
}

double WindowHost::Impl::behavior_deadline_s() const {
    if (behavior_deadline_hook.first == nullptr) {
        return std::numeric_limits<double>::infinity();
    }
    const double at_s = behavior_deadline_hook.first(behavior_deadline_hook.second);
    return std::isfinite(at_s) ? at_s : std::numeric_limits<double>::infinity();
}

double WindowHost::Impl::behavior_wait_seconds(double now_s) const {
    const double at_s = behavior_deadline_s();
    if (!std::isfinite(at_s)) {
        return std::numeric_limits<double>::infinity();
    }
    const double wait = at_s - now_s;
    return std::isfinite(wait) && wait > 0.0 ? wait : 0.0;
}

bool WindowHost::Impl::service_behavior_deadline(double now_s) {
    if (!(behavior_deadline_s() <= now_s)) {
        return false;
    }
    call_frame_tick_hook(now_s);
    // A tick that moved an output marks its owner dirty and schedules an update (which wakes the
    // scheduler); marking the loop ensures this iteration reaches begin_frame, whose tick flushes
    // the update. If the tick changed nothing the plan has no damage, so no present is produced.
    loop->mark_render_dirty();
    return true;
}

} // namespace tessera::app
