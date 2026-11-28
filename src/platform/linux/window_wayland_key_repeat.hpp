// SPDX-License-Identifier: MIT
//
// Client-side key repeat for the Wayland backend (issue #1075).
//
// A Wayland compositor never repeats keys: it sends `wl_keyboard.repeat_info(rate, delay)` once and
// the client synthesizes the repeats. This is the pure schedule: it holds one repeating key, takes
// the time as an argument (the seat feeds the monotonic HAL clock, a test feeds a fixed number),
// and reports how many repeats are due, so it is deterministic and display-free. Only the most
// recently pressed key repeats, which is what every toolkit does.

#pragma once

#include <cstdint>
#include <limits>

namespace tessera::hal::wayland {

class KeyRepeater {
public:
    // A stalled loop (a long frame, a suspended process) must not turn into a flood of repeats when
    // it resumes: at most this many fire at once and the rest of the backlog is dropped.
    static constexpr int kMaxBurst = 8;

    // `rate_per_second` of 0 (or less) disables repeat, per the protocol; a negative delay is 0.
    void configure(std::int32_t rate_per_second, std::int32_t delay_ms) noexcept;

    // Starts repeating `code` after the configured delay; replaces any key already repeating. A
    // no-op while repeat is disabled.
    void press(std::uint32_t code, double now_seconds) noexcept;

    // Stops repeating when `code` is the repeating key; releasing another key leaves it running.
    void release(std::uint32_t code) noexcept;
    void cancel() noexcept;

    [[nodiscard]] bool active() const noexcept {
        return active_;
    }
    [[nodiscard]] std::uint32_t code() const noexcept {
        return code_;
    }

    // When the next repeat is due; +infinity while nothing repeats.
    [[nodiscard]] double next_deadline() const noexcept {
        return active_ ? next_ : std::numeric_limits<double>::infinity();
    }

    // Repeats due at `now_seconds` (0 before the deadline), advancing the schedule past them.
    [[nodiscard]] int take_due(double now_seconds) noexcept;

private:
    bool active_ = false;
    std::uint32_t code_ = 0;
    double interval_ = 0.0; // seconds; 0 = disabled
    double delay_ = 0.0;
    double next_ = 0.0;
};

} // namespace tessera::hal::wayland
