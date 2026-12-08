// SPDX-License-Identifier: MIT

#include "tessera/appfw/timer_host.hpp"
#include "tessera/runtime/clock.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace tessera::appfw {

TimerHost::TimerHost(runtime::Clock& clock, runtime::TimerQueue& timers) noexcept
    : clock_(&clock),
      timers_(&timers) {}

bool TimerHost::arm_timeout(TimerSlot& slot, double delay_ms, std::function<void()> callback) {
    disarm(slot);
    if (!std::isfinite(delay_ms) || !callback) {
        return false;
    }
    const double deadline = clock_->now_seconds() + std::max(delay_ms, 0.0) / 1000.0;
    const std::optional<runtime::TimerId> id =
        timers_->schedule_one_shot(deadline, std::move(callback));
    if (!id) {
        return false;
    }
    slot.id = *id;
    slot.armed = true;
    return true;
}

bool TimerHost::arm_interval(TimerSlot& slot, double period_ms, std::function<void()> callback) {
    disarm(slot);
    if (!std::isfinite(period_ms) || !callback) {
        return false;
    }
    const double period = std::max(period_ms, kMinTimerIntervalMs) / 1000.0;
    const std::optional<runtime::TimerId> id =
        timers_->schedule_periodic(clock_->now_seconds() + period, period, std::move(callback));
    if (!id) {
        return false;
    }
    slot.id = *id;
    slot.armed = true;
    return true;
}

void TimerHost::disarm(TimerSlot& slot) noexcept {
    if (slot.armed) {
        (void)timers_->cancel(slot.id);
    }
    slot.armed = false;
}

} // namespace tessera::appfw
