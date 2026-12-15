// SPDX-License-Identifier: MIT
//
// The Win32 idle park of Window::wait_for_events: one bounded wait on the high-resolution timer,
// the host's wake event and the message queue. Split from window.cpp, which is over the
// file-size limit and must only shrink.

#pragma once

#include "tessera/hal/timer/steady_time.hpp"
#include "tessera/hal/wake_source.hpp"

#include <cstdint>
#include <functional>
#include <windows.h>

namespace tessera::hal::detail {

// Why one park ended.
enum class ParkOutcome : std::uint8_t {
    Wake,    // the host's completion wake fired
    Timeout, // the remaining budget (or the timer) elapsed
    Input,   // a message is queued; the caller drains it and re-checks
    Failed,  // the wait itself failed; the caller idles out the budget once
};

// Owns the lazily created waitable timer. Window thread only.
class Win32Parker {
public:
    Win32Parker() = default;
    Win32Parker(const Win32Parker&) = delete;
    Win32Parker& operator=(const Win32Parker&) = delete;
    ~Win32Parker();

    // Parks for at most `remaining_seconds` (> 0). `wake` may be null; it is only read here, so
    // the caller drains it on `ParkOutcome::Wake`.
    [[nodiscard]] ParkOutcome park(double remaining_seconds, const WakeSource* wake);
    // Parks with no deadline: the timer stays unarmed, so the wait ends only on input or the
    // completion wake (the settled idle park). Never returns Timeout.
    [[nodiscard]] ParkOutcome park_infinite(const WakeSource* wake);

private:
    // Null when the OS has no high-resolution timers.
    [[nodiscard]] HANDLE timer();

    HANDLE timer_ = nullptr;
    bool timer_failed_ = false;
};

// The bounded half of a Win32 event wait, as a free function so window.cpp - which is over its
// size budget - keeps only the owner-thread guard and the unbounded settled park. The four
// callables are the owning window's own operations (pump, pending check, park, wake drain), so
// no class internals cross the TU boundary; the semantics are byte-identical to the loop that
// lived in window.cpp.
[[nodiscard]] bool win32_wait_bounded(double timeout_seconds,
                                      const std::function<void()>& pump_messages,
                                      const std::function<bool()>& has_pending_events,
                                      const std::function<ParkOutcome(double)>& park,
                                      const std::function<void()>& drain_wake);

} // namespace tessera::hal::detail
