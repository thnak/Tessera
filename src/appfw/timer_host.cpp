// SPDX-License-Identifier: MIT

#include "tessera/appfw/timer_host.hpp"
#include "tessera/runtime/clock.hpp"

#include <algorithm>
#include <chrono>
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

double TimerHost::now_ms() const noexcept {
    return std::floor(clock_->now_seconds() * 1000.0) + epoch_offset_ms_;
}

void TimerHost::set_epoch_offset_ms(double offset_ms) noexcept {
    if (std::isfinite(offset_ms)) {
        epoch_offset_ms_ = offset_ms;
    }
}

double system_epoch_offset_ms(const runtime::Clock& clock) {
    const auto since_epoch = std::chrono::system_clock::now().time_since_epoch();
    const auto unix_ms = std::chrono::duration_cast<std::chrono::milliseconds>(since_epoch).count();
    return static_cast<double>(unix_ms) - std::floor(clock.now_seconds() * 1000.0);
}

void TimerHost::disarm(TimerSlot& slot) noexcept {
    if (slot.armed) {
        (void)timers_->cancel(slot.id);
    }
    slot.armed = false;
}

} // namespace tessera::appfw
