// SPDX-License-Identifier: MIT
//
// Locale-aware number and date/time rendering for the MessageFormat engine, from small CLDR subset
// tables compiled into the binary (docs/design/message-format.md section 8). Internal to
// `src/appfw`; no ICU data pack, no OS locale, no clock.

#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace tessera::appfw::message_format_detail {

enum class NumberKind : std::uint8_t { Decimal, Percent, Currency };

struct NumberStyle {
    NumberKind kind = NumberKind::Decimal;
    std::uint8_t min_fraction = 0;
    std::uint8_t max_fraction = 3; // ICU's default `{n, number}` shows at most three digits
    bool grouping = true;
    std::array<char, 4> currency{}; // ISO 4217 code, NUL-terminated, for NumberKind::Currency
};

enum class DateLength : std::uint8_t { Short, Medium, Long, Full };

struct DateTimeStyle {
    bool time = false;
    DateLength length = DateLength::Medium; // ICU's default style
};

// Parses the text after `{n, number,`: `integer`, `percent`, or an ICU number skeleton
// (`::percent`, `::currency/EUR`, `::.00`, `::.0##`, `::precision-integer`, `::group-off`, combined
// with spaces). False for anything else, so a style is never silently ignored.
[[nodiscard]] bool parse_number_style(std::string_view text, NumberStyle& style);

// Parses `short`, `medium`, `long` or `full`.
[[nodiscard]] bool parse_date_length(std::string_view text, DateLength& length) noexcept;

[[nodiscard]] std::string format_number(const NumberStyle& style, std::string_view locale,
                                        double value);

// `seconds` since the Unix epoch, rendered in UTC. False when out of the supported range (years
// 0001 to 9999) or not finite.
[[nodiscard]] bool format_date_time(const DateTimeStyle& style, std::string_view locale,
                                    double seconds, std::string& out);

} // namespace tessera::appfw::message_format_detail
