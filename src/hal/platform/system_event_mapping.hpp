// SPDX-License-Identifier: MIT
//
// Shared platform-to-SystemEvent mapping rules (ADR-142 landing 4): the OS watchers on Linux,
// Win32, Android and Web only "record", and these pure helpers turn what they observed into the
// one normalized SystemEvent taxonomy (docs/specs/os-events-v1.md sections 2-3). Header-only and
// allocation-free so each backend uses the same rule and the OS mapping is testable without a
// desktop.

#pragma once

#include "system_event_queue.hpp"
#include "tessera/hal/appearance.hpp"
#include "tessera/hal/event_reason.hpp"
#include "tessera/hal/system_event.hpp"
#include "tessera/hal/timer/steady_time.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace tessera::hal::detail {

// Monotonic nanoseconds for a platform-recorded SystemEvent (the same clock the runtime uses).
[[nodiscard]] inline std::int64_t system_event_timestamp_ns() noexcept {
    return static_cast<std::int64_t>(steady_now_seconds() * 1000000000.0);
}

// At most two events per appearance snapshot: color scheme first (ThemeChanged), then the
// reduced-motion preference (ReducedMotionChanged), both Settings category. The assumption bits
// count as a change (a fallback replaced by a measurement is a real change for a consumer that
// re-reads `Platform::appearance()`), exactly like `appearance_changed`. Returns the count
// written; a short `out` keeps the color-scheme event.
inline std::size_t system_events_for_appearance_change(const AppearancePreference& before,
                                                       const AppearancePreference& after,
                                                       std::span<SystemEvent> out) noexcept {
    const bool scheme_changed = before.color_scheme != after.color_scheme ||
                                before.assumed.color_scheme != after.assumed.color_scheme;
    const bool motion_changed = before.reduced_motion != after.reduced_motion ||
                                before.assumed.reduced_motion != after.assumed.reduced_motion;
    std::size_t count = 0;
    if (scheme_changed && count < out.size()) {
        SystemEvent event;
        event.type = OsEventType::ThemeChanged;
        event.reason = EventReason::System;
        out[count++] = event;
    }
    if (motion_changed && count < out.size()) {
        SystemEvent event;
        event.type = OsEventType::ReducedMotionChanged;
        event.reason = EventReason::System;
        out[count++] = event;
    }
    return count;
}

// Queues the appearance delta's events, stamped with the platform's monotonic clock. Returns the
// count queued (0 for a change the two preferences do not describe).
inline std::size_t queue_appearance_change(SystemEventQueue& queue,
                                           const AppearancePreference& before,
                                           const AppearancePreference& after,
                                           std::int64_t timestamp_ns) noexcept {
    std::array<SystemEvent, 2> events{};
    const std::size_t count = system_events_for_appearance_change(before, after, events);
    for (std::size_t index = 0; index < count; ++index) {
        events[index].timestamp_ns = timestamp_ns;
        (void)queue.inject(events[index]);
    }
    return count;
}

} // namespace tessera::hal::detail
