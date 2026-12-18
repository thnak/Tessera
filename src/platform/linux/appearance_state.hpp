// SPDX-License-Identifier: MIT
//
// The process's one Linux appearance source (ADR-142 landing 3): wraps `AppearancePortal` with a
// monotonic change generation so the platform owns the one D-Bus/portal subscription and each
// window observes a change at its own poll boundary. UI-thread only; the portal's snapshot and
// change flag are atomics, so the frame path never locks.

#pragma once

#include "appearance_portal.hpp"

#include <atomic>
#include <cstdint>

namespace tessera::hal::detail {

class AppearanceState final {
public:
    explicit AppearanceState(PortalTransportProvider* provider = nullptr)
        : portal_(provider) {}
    ~AppearanceState() {
        portal_.stop();
    }

    AppearanceState(const AppearanceState&) = delete;
    AppearanceState& operator=(const AppearanceState&) = delete;

    void start() {
        portal_.start();
    }
    void stop() {
        portal_.stop();
    }

    // The LAST measured snapshot, not a query (ADR-021: lock-free and allocation-free).
    [[nodiscard]] AppearancePreference snapshot() const noexcept {
        return portal_.snapshot();
    }

    // Consumes the portal's compare-and-clear flag into the generation and returns the current
    // generation. UI thread only; a window compares it against the value it last observed so every
    // window receives the normalized event once per change.
    [[nodiscard]] std::uint64_t generation() const noexcept {
        if (portal_.take_change()) {
            generation_.fetch_add(1, std::memory_order_acq_rel);
        }
        return generation_.load(std::memory_order_acquire);
    }
    [[nodiscard]] bool has_change(std::uint64_t seen) const noexcept {
        return generation() != seen;
    }
    // Non-consuming peek, for a wait predicate that must not swallow a change.
    [[nodiscard]] bool change_pending() const noexcept {
        return portal_.change_pending();
    }

private:
    mutable AppearancePortal portal_;
    mutable std::atomic<std::uint64_t> generation_{0};
};

} // namespace tessera::hal::detail
