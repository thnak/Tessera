// SPDX-License-Identifier: MIT
//
// Strict ISO 8601 parsing and formatting for the time types. Exact: integer arithmetic only, no
// locale, no floating point. Anything outside the grammar below is an error with a byte position.
//
// Date: YYYY-MM-DD, or [+-]YYYYYY for years outside 0000..9999 (expanded year).
// Time: THH:MM, THH:MM:SS or THH:MM:SS.f (1 to 6 digits; up to 9 when the extra digits are zero).
// Offset: Z or [+-]HH:MM (hours 00..23, minutes 00..59).
//
// The separator is an uppercase T; lowercase z, a space, a comma fraction and leap seconds are
// rejected.

#pragma once

#include "tessera/time/date_only.hpp"
#include "tessera/time/date_time_offset.hpp"
#include "tessera/time/instant.hpp"
#include "tessera/time/local_date_time.hpp"
#include "tessera/time/time_error.hpp"

#include <expected>
#include <string>
#include <string_view>
#include <variant>

namespace tessera::time {

// What a chart data string means: an absolute value (it had an offset) or a wall clock (it did
// not).
using TimeValue = std::variant<DateTimeOffset, LocalDateTime>;

[[nodiscard]] std::expected<DateOnly, TimeError> parse_date(std::string_view text);
// A date and time with no offset; an offset in the text is an error.
[[nodiscard]] std::expected<LocalDateTime, TimeError> parse_local_date_time(std::string_view text);
// A date and time with a required offset.
[[nodiscard]] std::expected<DateTimeOffset, TimeError>
parse_date_time_offset(std::string_view text);
[[nodiscard]] std::expected<Instant, TimeError> parse_instant(std::string_view text);
// A date (midnight), a local date-time or an absolute date-time, by what the text contains.
[[nodiscard]] std::expected<TimeValue, TimeError> parse_time_value(std::string_view text);
// "Z" or "[+-]HH:MM" alone; the result is minutes east of UTC.
[[nodiscard]] std::expected<int, TimeError> parse_utc_offset(std::string_view text);

[[nodiscard]] std::string format_date(const DateOnly& date);
// Seconds always, then the fraction with trailing zeros trimmed and omitted when zero.
[[nodiscard]] std::string format_local_date_time(const LocalDateTime& value);
// The local time at the value's own offset and the offset ("Z" for 0).
[[nodiscard]] std::expected<std::string, TimeError>
format_date_time_offset(const DateTimeOffset& value);
// UTC, with a "Z" suffix.
[[nodiscard]] std::expected<std::string, TimeError> format_instant(Instant instant);
[[nodiscard]] std::string format_utc_offset(int offset_minutes);

} // namespace tessera::time
