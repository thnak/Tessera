// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/stock_calendar.hpp"

#include <algorithm>

namespace tessera::ui::chart {
namespace {

using tessera::time::DateOnly;
using tessera::time::Instant;
using tessera::time::LocalDateTime;

constexpr int kMinutesPerDay = 1440;

// The instant of local `minute` on `date` (1440 is the next midnight).
std::expected<Instant, StockScaleError> session_instant(const tessera::time::TimeZone& zone,
                                                        DateOnly date, int minute) {
    std::optional<LocalDateTime> local;
    if (minute >= kMinutesPerDay) {
        if (const auto next = DateOnly::from_days_since_epoch(date.days_since_epoch() + 1)) {
            local = LocalDateTime::from_date(*next);
        }
    } else {
        local =
            LocalDateTime::make(date.year(), date.month(), date.day(), minute / 60, minute % 60);
    }
    if (!local) {
        return std::unexpected(StockScaleError::InvalidRange);
    }
    const auto resolved = zone.to_instant(*local);
    if (!resolved) {
        return std::unexpected(StockScaleError::InvalidRange);
    }
    return resolved->instant;
}

} // namespace

StockCalendar StockCalendar::weekdays(int open_minute, int close_minute,
                                      tessera::time::TimeZone zone) {
    StockCalendar calendar;
    calendar.zone = zone;
    for (std::size_t day = 0; day < 5; ++day) {
        calendar.sessions[day].push_back({open_minute, close_minute});
    }
    return calendar;
}

int stock_weekday(DateOnly date) noexcept {
    // 1970-01-01 was a Thursday (index 3).
    return static_cast<int>(tessera::time::floor_mod(date.days_since_epoch() + 3, 7));
}

bool stock_calendar_valid(const StockCalendar& calendar) noexcept {
    bool any = false;
    for (const auto& day : calendar.sessions) {
        int previous_close = 0;
        for (const StockSession& s : day) {
            if (s.open_minute < previous_close || s.close_minute <= s.open_minute ||
                s.close_minute > kMinutesPerDay) {
                return false;
            }
            previous_close = s.close_minute;
            any = true;
        }
    }
    return any;
}

std::expected<StockBusinessScale, StockScaleError>
StockBusinessScale::make(const StockCalendar& calendar, Instant from, Instant to) {
    if (!stock_calendar_valid(calendar)) {
        return std::unexpected(StockScaleError::InvalidCalendar);
    }
    if (to < from) {
        return std::unexpected(StockScaleError::InvalidRange);
    }
    const auto first = calendar.zone.to_local(from);
    const auto last = calendar.zone.to_local(to);
    if (!first || !last) {
        return std::unexpected(StockScaleError::InvalidRange);
    }
    const std::int64_t day0 = first->date().days_since_epoch();
    const std::int64_t day1 = last->date().days_since_epoch();
    if (day1 - day0 + 1 > kStockMaxScaleDays) {
        return std::unexpected(StockScaleError::TooManyDays);
    }
    std::vector<DateOnly> holidays = calendar.holidays;
    std::ranges::sort(holidays);

    StockBusinessScale scale;
    for (std::int64_t day = day0; day <= day1; ++day) {
        const auto date = DateOnly::from_days_since_epoch(day);
        if (!date) {
            return std::unexpected(StockScaleError::InvalidRange);
        }
        if (std::ranges::binary_search(holidays, *date)) {
            continue;
        }
        for (const StockSession& s :
             calendar.sessions[static_cast<std::size_t>(stock_weekday(*date))]) {
            const auto open = session_instant(calendar.zone, *date, s.open_minute);
            const auto close = session_instant(calendar.zone, *date, s.close_minute);
            if (!open || !close) {
                return std::unexpected(StockScaleError::InvalidRange);
            }
            const auto length = open->micros_until(*close);
            if (!length || *length <= 0) {
                continue; // a session the zone made empty
            }
            scale.sessions_.push_back({*open, *close, scale.total_us_, *date});
            scale.total_us_ += *length;
        }
    }
    if (scale.sessions_.empty()) {
        return std::unexpected(StockScaleError::NoSessions);
    }
    return scale;
}

std::int64_t StockBusinessScale::offset_us(Instant t) const noexcept {
    // The last session that opens at or before t.
    const auto it = std::ranges::upper_bound(sessions_, t, {}, &StockSessionSpan::open);
    if (it == sessions_.begin()) {
        return 0;
    }
    const StockSessionSpan& s = *(it - 1);
    const std::int64_t inside = s.open.micros_until(t < s.close ? t : s.close).value_or(0);
    return s.before_us + inside;
}

double StockBusinessScale::to_unit(Instant t) const noexcept {
    return total_us_ > 0 ? static_cast<double>(offset_us(t)) / static_cast<double>(total_us_) : 0.0;
}

Instant StockBusinessScale::instant_at_offset(std::int64_t offset) const noexcept {
    offset = std::clamp<std::int64_t>(offset, 0, total_us_);
    const auto it = std::ranges::upper_bound(sessions_, offset, {}, &StockSessionSpan::before_us);
    if (it == sessions_.begin()) {
        return sessions_.front().open;
    }
    const StockSessionSpan& s = *(it - 1);
    const std::int64_t inside = offset - s.before_us;
    const Instant at = s.open.plus_micros(inside).value_or(s.close);
    return at < s.close ? at : s.close;
}

StockBusinessTicks StockBusinessScale::ticks(int target_ticks) const {
    StockBusinessTicks out;
    const auto target = static_cast<std::size_t>(std::clamp(target_ticks, 2, 100));
    std::vector<Instant> opens; // the first session of each local day
    for (std::size_t i = 0; i < sessions_.size(); ++i) {
        if (i == 0 || !(sessions_[i].date == sessions_[i - 1].date)) {
            opens.push_back(sessions_[i].open);
        }
    }
    if (opens.size() >= 2) {
        const std::size_t stride = (opens.size() + target - 1) / target;
        for (std::size_t i = 0; i < opens.size(); i += stride) {
            out.ticks.push_back(opens[i]);
        }
        out.kind = StockTickKind::SessionDay;
        return out;
    }
    out.kind = StockTickKind::Even;
    for (std::size_t i = 0; i < target; ++i) {
        const Instant at = instant_at_offset(total_us_ * static_cast<std::int64_t>(i) /
                                             static_cast<std::int64_t>(target));
        if (out.ticks.empty() || at > out.ticks.back()) {
            out.ticks.push_back(at);
        }
    }
    return out;
}

} // namespace tessera::ui::chart
