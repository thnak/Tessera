// SPDX-License-Identifier: MIT
//
// The observable bridge for process-level system events (ADR-142 landing 4): a typed
// `Observable<SystemEventBatch>` owned by the app scope, published once per tick with the
// platform's drained, coalesced and ordered `hal::SystemEvent`s. Services observe it through the
// existing `Observable` subscription path, so notifications coalesce to one scheduler flush per
// tick, no callback runs inside the platform callback, and an unchanged batch costs no
// notification.
//
// #1849 adds the typed per-class observable cells on top of this generic batch; this header is the
// one seam they extend instead of adding a second event path.

#pragma once

#include "tessera/appfw/observable.hpp"
#include "tessera/hal/system_event.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace tessera::appfw {

// The platform ring holds at most 64 events (`kMaxSystemEvents`); one tick's drained batch fits
// that bound after coalescing.
inline constexpr std::size_t kMaxSystemEventBatch = 64;

// One tick's delivered system events, in the platform's section 3 order. A plain value: no heap.
struct SystemEventBatch {
    std::array<hal::SystemEvent, kMaxSystemEventBatch> events{};
    std::uint8_t count = 0;

    [[nodiscard]] std::span<const hal::SystemEvent> span() const noexcept {
        return std::span<const hal::SystemEvent>(events.data(), count);
    }

    friend constexpr bool operator==(const SystemEventBatch&, const SystemEventBatch&) = default;
};

class SystemEventBridge {
public:
    // `scheduler` is the app's (or a headless test's) `UpdateScheduler`; it must outlive the
    // bridge.
    explicit SystemEventBridge(ui::UpdateScheduler& scheduler)
        : events_(scheduler, SystemEventBatch{}) {}

    SystemEventBridge(const SystemEventBridge&) = delete;
    SystemEventBridge& operator=(const SystemEventBridge&) = delete;
    SystemEventBridge(SystemEventBridge&&) = delete;
    SystemEventBridge& operator=(SystemEventBridge&&) = delete;

    // Takes one tick's drained events (already in section 3 order and coalesced by the platform).
    // An empty span is a no-op; an oversized span keeps the first kMaxSystemEventBatch events.
    // Returns true when the observable value moved (the next scheduler flush notifies observers).
    bool publish(std::span<const hal::SystemEvent> events) {
        if (events.empty()) {
            return false;
        }
        SystemEventBatch batch;
        const std::size_t count = std::min(events.size(), batch.events.size());
        std::copy_n(events.begin(), count, batch.events.begin());
        batch.count = static_cast<std::uint8_t>(count);
        return events_.set(std::move(batch));
    }

    [[nodiscard]] Observable<SystemEventBatch>& events() noexcept {
        return events_;
    }
    [[nodiscard]] const Observable<SystemEventBatch>& events() const noexcept {
        return events_;
    }

private:
    Observable<SystemEventBatch> events_;
};

} // namespace tessera::appfw
