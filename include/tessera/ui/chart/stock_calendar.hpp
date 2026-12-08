// SPDX-License-Identifier: MIT
//
// Business-time axis of the StockChart (docs/design/chart-time-model.md section 5): a scale that
// maps Instants to a compressed axis made only of trading time, so nights, weekends and holidays
// take no width. It is built on the Instant and zone rules of the time model and is not a mode of
// the linear scale.
//
// A StockCalendar lists the sessions of each weekday as local wall-clock minutes ([open, close),
// 0 <= open < close <= 1440, no session crosses midnight), a holiday list and the zone the minutes
// are read in. StockBusinessScale::make enumerates the sessions that fall on the local days of a
// range, once; the mapping is then a binary search over the session list:
//
//   offset_us(t)         trading microseconds before t (an instant in a gap counts the trading time
//                        before it, so it shares the offset of the next open)
//   instant_at_offset(o) the inverse: o inside a session maps to its instant, an offset that is
//                        exactly the end of one session and the start of the next maps to the
//                        next open
//
// Both clamp to [0, total_us()]. A zone session boundary that does not exist (a DST gap) is
// resolved with the zone's default policy. Bounded: a range of more than kStockMaxScaleDays local
// days is refused.

#pragma once

#include "tessera/time/date_only.hpp"
#include "tessera/time/instant.hpp"
#include "tessera/time/time_zone.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace tessera::ui::chart {

inline constexpr int kStockMaxScaleDays = 20'000;

struct StockSession {
    int open_minute = 0;  // minutes after local midnight
    int close_minute = 0; // exclusive, up to 1440
};

struct StockCalendar {
    tessera::time::TimeZone zone;
    // Sessions of each weekday, Monday (index 0) to Sunday (index 6), sorted and not overlapping.
    std::array<std::vector<StockSession>, 7> sessions;
    std::vector<tessera::time::DateOnly> holidays;

    // Monday to Friday, one session.
    [[nodiscard]] static StockCalendar weekdays(int open_minute, int close_minute,
                                                tessera::time::TimeZone zone = {});
};

// 0 for Monday to 6 for Sunday.
[[nodiscard]] int stock_weekday(tessera::time::DateOnly date) noexcept;

// True when every session is inside the day, sorted, not overlapping, and at least one exists.
[[nodiscard]] bool stock_calendar_valid(const StockCalendar& calendar) noexcept;

enum class StockScaleError : std::uint8_t {
    InvalidCalendar, // stock_calendar_valid is false
    InvalidRange,    // to < from, or the zone cannot place an end of the range
    TooManyDays,     // more than kStockMaxScaleDays local days
    NoSessions,      // no trading time in the range (all holidays and closed days)
};

struct StockSessionSpan {
    tessera::time::Instant open;
    tessera::time::Instant close;
    std::int64_t before_us = 0; // trading microseconds in all earlier sessions
    tessera::time::DateOnly date;
};

enum class StockTickKind : std::uint8_t {
    SessionDay, // the open of a trading day, thinned to the target count
    Even,       // fewer than two trading days: evenly spaced in trading time
};

struct StockBusinessTicks {
    std::vector<tessera::time::Instant> ticks;
    StockTickKind kind = StockTickKind::SessionDay;
};

class StockBusinessScale {
public:
    // The sessions on the local days from the day of `from` through the day of `to`, whole.
    [[nodiscard]] static std::expected<StockBusinessScale, StockScaleError>
    make(const StockCalendar& calendar, tessera::time::Instant from, tessera::time::Instant to);

    [[nodiscard]] std::int64_t total_us() const noexcept {
        return total_us_;
    }
    [[nodiscard]] std::span<const StockSessionSpan> sessions() const noexcept {
        return sessions_;
    }

    [[nodiscard]] std::int64_t offset_us(tessera::time::Instant t) const noexcept;
    [[nodiscard]] double to_unit(tessera::time::Instant t) const noexcept;
    [[nodiscard]] tessera::time::Instant instant_at_offset(std::int64_t offset) const noexcept;

    // About `target_ticks` ticks (2 to 100), strictly increasing, inside the scale.
    [[nodiscard]] StockBusinessTicks ticks(int target_ticks = 6) const;

private:
    std::vector<StockSessionSpan> sessions_;
    std::int64_t total_us_ = 0;
};

} // namespace tessera::ui::chart
