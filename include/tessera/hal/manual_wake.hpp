// SPDX-License-Identifier: MIT
//
// The deterministic wake handle (issue #1852): what a headless integration or a test signals so a
// host loop's wait ends without any wall-clock dependence. `hal::WakeHandle` is the fd/OS-event
// pair a loop adds to its own wait; this is the null/test-side counterpart, with no descriptor, so
// the loop joins it by calling `wait_until()` (or by pumping `hal::ManualPlatform`, which parks on
// one).
//
// The contract is the same one every wake obeys: a signal before a wait is remembered, so a
// producer that races the park is never lost; a burst is one wake; a signal while parked ends the
// wait; and `drain()` clears it for the next wait. It is copyable and movable, and every copy
// signals the same wake, so a caller may hand one to a producer thread or to the host's I/O
// completion and keep another. Constructing a handle allocates one shared control block;
// signalling never allocates.

#pragma once

#include "tessera/hal/event_source.hpp"
#include "tessera/hal/wake_source.hpp"

#include <memory>

namespace tessera::hal {

class ManualWakeHandle {
public:
    ManualWakeHandle() = default;

    // Any thread. Idempotent: signalling an already-signalled handle stays signalled.
    void signal() noexcept {
        if (source_ != nullptr) {
            source_->wake();
        }
    }

    // Waiting (UI) thread only: clears a signalled wake so the next wait blocks again.
    void drain() noexcept {
        if (source_ != nullptr) {
            source_->drain();
        }
    }

    // Waiting (UI) thread only. Blocks until signalled or `deadline_seconds` (steady clock);
    // returns true when signalled. A past or non-finite deadline polls and returns immediately, so
    // a signal that raced the park is still observed.
    [[nodiscard]] bool wait_until(double deadline_seconds) {
        return source_ != nullptr && source_->wait_until(deadline_seconds);
    }

    // The loop's wait-set form. The manual handle has no OS primitive (`{-1, nullptr}`), so a loop
    // joins it through `wait_until()`; kept in the same shape as `WakeHandle` so an integration can
    // treat both uniformly.
    [[nodiscard]] WakeHandle handle() const noexcept {
        return source_ != nullptr ? WakeHandle{source_->file_descriptor(), source_->os_event()}
                                  : WakeHandle{};
    }

private:
    std::shared_ptr<WakeSource> source_ = create_manual_wake_source();
};

} // namespace tessera::hal
