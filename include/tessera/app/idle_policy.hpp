// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/runtime/frame_pacer.hpp"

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

} // namespace tessera::app
