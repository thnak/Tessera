// SPDX-License-Identifier: MIT

// The host-owned caret blink (docs/specs/text-editing-v1.md section 12), split out of
// window_lifecycle.cpp when the per-frame behavior tick pushed that file past its 500-line cap.

#include "window_impl.hpp"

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
    if (options.caret_target_fn == nullptr) {
        return;
    }
    caret_target = options.caret_target_fn(options.caret_target_user);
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

} // namespace tessera::app
