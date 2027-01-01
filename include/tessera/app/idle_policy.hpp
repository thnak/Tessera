// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/runtime/frame_pacer.hpp"
#include "tessera/runtime/timer_queue.hpp"

#include <cstdint>

namespace tessera::app {

// Bounds for one idle iteration of the window driver (docs/design/game-loop.md section 9).
//
// The driver never sleeps for a fixed amount: it parks on the bounded platform wait for the
// pacer's next deadline. The clamp matters because an uncapped pacer has no future deadline (a
// present is due immediately) and a settled scene still has to park instead of polling; the bound
// also caps how late a frame request or an input event can be noticed after a long park.
inline constexpr double kMaxIdleWaitSeconds = 0.25;

// Backoff after a frame could not be produced this iteration (both slots in flight, no swapchain
// image, a surface that has to be recreated). The slot may free on any GPU completion, so the
// retry is short and bounded; it is a retry yield, not the idle policy.
inline constexpr double kFrameRetryWaitSeconds = 0.002;

// Wait between host frames that drew nothing and asked for another, when the pacer has no cadence.
inline constexpr double kUnpresentedFrameWaitSeconds = 1.0 / 60.0;

// Poll cadence while a worker rasterizes the glyphs of a new text scale step.
inline constexpr double kScaleStepPollSeconds = 0.004;

// Such a frame never advances the pacer, so the pacer keeps answering "now"; without this wait the
// loop would spin on it (`interval_seconds` is the pacer's cadence, 0 when it has none).
[[nodiscard]] constexpr double unpresented_wait_seconds(double interval_seconds) noexcept {
    return interval_seconds > 0.0 ? interval_seconds : kUnpresentedFrameWaitSeconds;
}

// Park ceiling while an `ActivityGuard` is held (app/activity_guard.hpp): capture/compute/export
// work that asked not to be suspended ("do not suspend while this runs") re-checks at this
// cadence instead of parking for the full idle clamp, so a suspend that lands on the long park
// cannot strand it. 10 ms: one wake per poll keeps an active-but-settled app cheap (no spin)
// while cutting any suspended park short within one poll slice. This header stays pure
// arithmetic - the count itself lives in ActivityRegistry (atomics, a mutex, a bounded table),
// and only this pre-read boolean and cadence cross into the join below.
inline constexpr double kActivityPollSeconds = 0.01;

// Seconds until the pacer's next present deadline, clamped to [0, max_wait]. Returns 0 when the
// pacer says a frame is due now (including uncapped pacing) or schedules no positive wait, so a
// caller can never sleep past a deadline. A non-finite or non-positive `max_wait` degrades to 0.
[[nodiscard]] constexpr double pacer_wait_seconds(const runtime::PaceDecision& decision,
                                                  double max_wait = kMaxIdleWaitSeconds) noexcept {
    const double cap = max_wait > 0.0 ? max_wait : 0.0;
    if (decision.render_now || !(decision.wait_seconds > 0.0)) {
        return 0.0;
    }
    return decision.wait_seconds < cap ? decision.wait_seconds : cap;
}

// Idle budget for an iteration that has no frame to present (a settled scene, or a host frame the
// damage plan did not make due): the pacer deadline when one is scheduled, otherwise the full
// clamp so a static scene really parks and wakes on input/timer/completion events.
[[nodiscard]] constexpr double idle_wait_seconds(const runtime::PaceDecision& decision,
                                                 double max_wait = kMaxIdleWaitSeconds) noexcept {
    const double wait = pacer_wait_seconds(decision, max_wait);
    if (wait > 0.0) {
        return wait;
    }
    return max_wait > 0.0 ? max_wait : 0.0;
}

// The single-window driver's park budget: the nearer of the pacer deadline and the runtime loop's
// next timer, clamped to the same bound. The timer is a wake source (ADR-050 section 5 item 2),
// so a driver that parks only on the pacer wakes late for every timer tick -- and, on the first
// run after a build, only wakes early on input, so a fast mouse drag delivers the accumulated
// periods in a burst and the driven counters run ahead of wall time (issues #1292/#1293). The
// group driver already joins both deadlines in `WindowDevice::next_wait_seconds`; this is the
// same join for the per-window loop. `kNoDeadline` (no timer armed) never shortens the park, and
// a due timer (a zero wait) asks for no park at all.
[[nodiscard]] constexpr double
idle_wait_with_timer_seconds(const runtime::PaceDecision& decision, double timer_wait_seconds,
                             double max_wait = kMaxIdleWaitSeconds) noexcept {
    const double pacer_wait = idle_wait_seconds(decision, max_wait);
    if (!(timer_wait_seconds < pacer_wait)) {
        return pacer_wait;
    }
    const double cap = max_wait > 0.0 ? max_wait : 0.0;
    if (!(timer_wait_seconds > 0.0)) {
        return 0.0;
    }
    return timer_wait_seconds < cap ? timer_wait_seconds : cap;
}

// The single-window driver's park budget under held activity: `idle_wait_with_timer_seconds`
// with the clamp shortened to the activity poll while someone holds an `ActivityGuard` (the
// pre-read `has_active` of `app::ActivityRegistry`, app/activity_guard.hpp), so a settled park is
// cut to the poll instead of the full clamp and the held work is re-checked promptly - neither a
// frame nor a present is requested, the suspend is only deferred. With nothing held this is
// exactly `idle_wait_with_timer_seconds`: the clamp, the nearer deadline and the due-timer zero
// all survive, so the activity join can never lengthen a park past an already-nearer deadline
// (a due timer still asks for no park), and a non-positive or non-finite `activity_poll` degrades
// the active case to no park at all rather than an unbounded one - the same degenerate-budget
// rule the clamp above follows.
[[nodiscard]] constexpr double
idle_wait_with_activity_seconds(const runtime::PaceDecision& decision, double timer_wait_seconds,
                                bool has_active, double max_wait = kMaxIdleWaitSeconds,
                                double activity_poll = kActivityPollSeconds) noexcept {
    if (!has_active) {
        return idle_wait_with_timer_seconds(decision, timer_wait_seconds, max_wait);
    }
    const double poll = activity_poll > 0.0 ? activity_poll : 0.0;
    const double cap = max_wait > 0.0 ? max_wait : 0.0;
    const double park_cap = poll < cap ? poll : cap;
    return idle_wait_with_timer_seconds(decision, timer_wait_seconds, park_cap);
}

// The settled park with every wake source joined: the nearer of the pacer deadline, the runtime
// timer deadline, and the next prompt wake (the caret visibility flip, or zero while a text scale
// step is in flight), shortened to the activity poll while an `ActivityGuard` is held. A due
// anything still asks for no park. Unlike the older joins the default ceiling is
// `runtime::kNoDeadline`: with an uncapped pacer, no timer, no caret, no prompt work and no guard
// the result is infinity - the driver parks on the backend's unbounded wait
// (`Platform::supports_infinite_wait`) or falls back to `kMaxIdleWaitSeconds` there, so a settled
// app no longer wakes on the 250 ms clamp. A caret flip dirties exactly one field, so missing it
// would freeze the blink; `tick_caret()` still owns the flip and this only bounds the park. A
// caret blink joins as its exact next flip (`CaretBlink::next_transition_seconds`), not as a poll
// cadence. Extra sources join by passing the nearer of their deadlines as `caret_wait_seconds`
// (the "next prompt wake"): a text scale step in flight is passed as a zero wait by the driver so
// the loop keeps ticking until the step lands. `max_wait` remains as an explicit ceiling for
// callers that need one.
[[nodiscard]] constexpr double
idle_wait_settled_seconds(const runtime::PaceDecision& decision, double timer_wait_seconds,
                          double caret_wait_seconds, bool has_active,
                          double max_wait = runtime::kNoDeadline) noexcept {
    const double activity_wait =
        idle_wait_with_activity_seconds(decision, timer_wait_seconds, has_active, max_wait);
    const double caret_capped = caret_wait_seconds < max_wait ? caret_wait_seconds : max_wait;
    if (!(caret_capped < activity_wait)) {
        return activity_wait;
    }
    return caret_capped > 0.0 ? caret_capped : 0.0;
}

// True when a produced host frame must be painted and presented. A frame the runtime requested but
// that changed nothing (a wake with no damage) is skipped so it submits no GPU work; `force` is
// the bounded CI path (`run(max_frames > 0)`), which paints even a settled scene.
[[nodiscard]] constexpr bool should_present(bool frame_due, bool has_damage, bool force) noexcept {
    return force || (frame_due && has_damage);
}

// True when a present left the surface showing a stale image that the loop must redraw at the
// recreated swapchain's size: the swapchain was out of date (the frame was dropped), or it was
// suboptimal for a window whose size differs from the swapchain extent. A matching extent with
// Suboptimal is a mode/transform hint only and needs nothing; a zero window size (minimized) never
// asks for a repaint.
[[nodiscard]] constexpr bool present_needs_repaint(bool out_of_date, bool suboptimal,
                                                   std::uint32_t swapchain_width,
                                                   std::uint32_t swapchain_height,
                                                   std::uint32_t window_width,
                                                   std::uint32_t window_height) noexcept {
    if (out_of_date) {
        return true;
    }
    return suboptimal && window_width > 0 && window_height > 0 &&
           (swapchain_width != window_width || swapchain_height != window_height);
}

// True when a window snapshot has an area a frame can be produced for: both the physical size (the
// swapchain extent) and the logical size (the root layout size, which AppHost::resize rejects
// below one) are at least one. A window dragged to nothing, or a high-DPI window one pixel wide
// whose logical width rounds to zero, reports a zero area without being minimized; it must pause
// instead of reaching a zero-sized swapchain, render target or layout
// (docs/design/window-resize.md).
[[nodiscard]] constexpr bool viewport_has_area(std::uint32_t physical_width,
                                               std::uint32_t physical_height,
                                               std::uint32_t logical_width,
                                               std::uint32_t logical_height) noexcept {
    return physical_width > 0 && physical_height > 0 && logical_width > 0 && logical_height > 0;
}

// Budget for swapchain recreations while the OS drives a live resize. Every distinct size during a
// drag needs a new swapchain, and a fast drag asks for one per size message. The compositor
// releases retired Win32 swapchains lazily, so a sustained twenty a second piled gigabytes of VRAM
// into dwm.exe and the window stopped answering after a minute or two; four a second stayed flat
// (measured). A token bucket keeps short drags fully responsive (the burst) and bounds a long one
// to the sustained rate. Frames refused a token are dropped and retried from the live-frame timer;
// the main loop repaints the final size when the drag ends (docs/design/window-resize.md).
inline constexpr double kLiveRecreateBurst = 12.0;
inline constexpr double kLiveRecreatePerSecond = 6.0;

class LiveRecreateBudget {
public:
    // Takes one recreation if the bucket holds one, refilling for the time since the last call.
    // Time going backwards refills nothing.
    [[nodiscard]] constexpr bool take(double now_seconds,
                                      double per_second = kLiveRecreatePerSecond,
                                      double burst = kLiveRecreateBurst) noexcept {
        if (!primed_) {
            primed_ = true;
            tokens_ = burst;
        } else if (now_seconds > last_seconds_) {
            tokens_ += (now_seconds - last_seconds_) * per_second;
            tokens_ = tokens_ < burst ? tokens_ : burst;
        }
        last_seconds_ = now_seconds;
        if (tokens_ < 1.0) {
            return false;
        }
        tokens_ -= 1.0;
        return true;
    }

private:
    bool primed_ = false;
    double tokens_ = 0.0;
    double last_seconds_ = 0.0;
};

} // namespace tessera::app
