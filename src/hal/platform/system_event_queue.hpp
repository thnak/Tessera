// SPDX-License-Identifier: MIT
//
// The bounded process-level system-event ring shared by every `hal::Platform` (ADR-142 landing 4).
// It owns the one `OsEventSequence`, validates and stamps injected events, drops the oldest on
// overflow and coalesces/orders a tick's events through `coalesce_system_events`, so the headless
// stub and every OS backend follow the same rules (docs/specs/os-events-v1.md section 3).
//
// Thread-safe for the injection rule (a test or host may inject from another thread); `poll` runs
// on the UI thread at the tick boundary.

#pragma once

#include "tessera/hal/system_event.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <mutex>
#include <span>

namespace tessera::hal::detail {

inline constexpr std::size_t kSystemEventCapacity = 64;

class SystemEventQueue {
public:
    SystemEventQueue() = default;
    SystemEventQueue(const SystemEventQueue&) = delete;
    SystemEventQueue& operator=(const SystemEventQueue&) = delete;

    // Queues one event: an unstamped event (sequence 0) is stamped, a stale sequence or a
    // non-system/unknown type is refused and counted. A full ring drops its oldest event and
    // counts it. Returns true when queued. Any thread.
    bool inject(SystemEvent event) noexcept {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (!system_event_type_is_valid(event.type)) {
            ++rejected_;
            return false;
        }
        if (event.sequence == 0) {
            event.sequence = sequence_.next();
        } else if (os_event_sequence_is_stale(event.sequence, sequence_.newest())) {
            ++rejected_;
            return false;
        } else {
            sequence_.value = event.sequence;
        }
        if (count_ == events_.size()) {
            head_ = (head_ + 1) % events_.size();
            --count_;
            ++dropped_;
        }
        events_[(head_ + count_) % events_.size()] = event;
        ++count_;
        return true;
    }

    // Coalesces and orders this tick's queued events into `out` and returns the count delivered.
    // What did not fit stays queued, already ordered and coalesced, for the next poll.
    std::size_t poll(std::span<SystemEvent> out) noexcept {
        const std::lock_guard<std::mutex> lock(mutex_);
        std::array<SystemEvent, kSystemEventCapacity> raw{};
        std::array<SystemEvent, kSystemEventCapacity> ordered{};
        for (std::size_t index = 0; index < count_; ++index) {
            raw[index] = events_[(head_ + index) % events_.size()];
        }
        const std::size_t available =
            coalesce_system_events(std::span<const SystemEvent>(raw.data(), count_), ordered);
        const std::size_t delivered = std::min(available, out.size());
        std::copy_n(ordered.begin(), delivered, out.begin());
        head_ = 0;
        count_ = available - delivered;
        std::copy(ordered.begin() + static_cast<std::ptrdiff_t>(delivered),
                  ordered.begin() + static_cast<std::ptrdiff_t>(available), events_.begin());
        return delivered;
    }

    [[nodiscard]] bool empty() const noexcept {
        const std::lock_guard<std::mutex> lock(mutex_);
        return count_ == 0;
    }
    [[nodiscard]] std::size_t dropped() const noexcept {
        const std::lock_guard<std::mutex> lock(mutex_);
        return dropped_;
    }
    [[nodiscard]] std::size_t rejected() const noexcept {
        const std::lock_guard<std::mutex> lock(mutex_);
        return rejected_;
    }

private:
    mutable std::mutex mutex_;
    std::array<SystemEvent, kSystemEventCapacity> events_{};
    std::size_t head_ = 0;
    std::size_t count_ = 0;
    OsEventSequence sequence_;
    std::size_t dropped_ = 0;
    std::size_t rejected_ = 0;
};

} // namespace tessera::hal::detail
