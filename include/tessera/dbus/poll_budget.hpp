// SPDX-License-Identifier: MIT
//
// The bound on one synchronous request/reply exchange (issue #1485).
//
// The original bound counted only reads that reported `WouldBlock`, which assumes a wedged peer
// eventually goes quiet. A peer that always has a complete message to hand back (signals, unrelated
// calls, forged replies) never reports `WouldBlock`, so the count never moves and the I/O worker is
// pinned indefinitely. A wall-clock deadline bounds that case; the poll count still bounds a peer
// that goes silent without costing a clock read per message when no deadline is configured.
//
// Pure over its arguments, so a test drives it without a bus, a socket or the clock.

#pragma once

namespace tessera::dbus {

struct PollBudget {
    // Empty reads still tolerated. A value of 0 or less is exhausted immediately.
    int polls = 1;
    // Wall-clock bound from `begin()`, in seconds. Zero or less disables that bound.
    double timeout_seconds = 0.0;
    // Absolute instant on the caller's clock, set by `begin()`.
    double deadline_seconds = 0.0;

    // Starts the wall-clock bound at `now_seconds`. No-op when the timeout is disabled.
    void begin(double now_seconds) noexcept {
        deadline_seconds = timeout_seconds > 0.0 ? now_seconds + timeout_seconds : 0.0;
    }

    // True once the deadline has passed or the poll count is spent.
    [[nodiscard]] bool expired(double now_seconds) const noexcept {
        if (polls <= 0) {
            return true;
        }
        return timeout_seconds > 0.0 && now_seconds >= deadline_seconds;
    }

    // Counts one empty read; false when the poll count is now spent.
    [[nodiscard]] bool spend_poll() noexcept {
        --polls;
        return polls > 0;
    }
};

} // namespace tessera::dbus
