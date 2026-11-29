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
enum class Notation : std::uint8_t { Standard, CompactShort, CompactLong, Scientific };

struct NumberStyle {
    NumberKind kind = NumberKind::Decimal;
    std::uint8_t min_fraction = 0;
    std::uint8_t max_fraction = 3; // ICU's default `{n, number}` shows at most three digits
    bool grouping = true;
    Notation notation = Notation::Standard;
    std::uint8_t min_integer = 1;
    std::string prefix; // literal text of a `#,##0.00` pattern around the digits
    std::string suffix;
    std::array<char, 4> currency{}; // ISO 4217 code, NUL-terminated, for NumberKind::Currency
};

enum class DateLength : std::uint8_t { Short, Medium, Long, Full };

struct DateTimeStyle {
    bool time = false;
    DateLength length = DateLength::Medium; // ICU's default style
};

// Parses the text after `{n, number,`: `integer`, `percent`, an ICU number skeleton (`::percent`,
// `::currency/EUR`, `::.00`, `::.0##`, `::precision-integer`, `::group-off`, `::compact-short`,
// `::compact-long`, `::scientific`, combined with spaces) or a DecimalFormat pattern (`#,##0.00`,
// `000.#`, `#,##0%`, quoted literal prefix/suffix). False for anything else, so a style is never
// silently ignored.
[[nodiscard]] bool parse_number_style(std::string_view text, NumberStyle& style);

// Compact notation digits of a non-negative |magnitude|: integer and fraction digits (two
// significant digits below 100 of the scale, integers above) and the scale suffix, which carries
// its own space.
struct CompactDigits {
    std::string integer;
    std::string fraction;
    std::string_view suffix;
};
[[nodiscard]] CompactDigits compact_digits(double magnitude, bool long_form,
                                           std::string_view language);

// Parses `short`, `medium`, `long` or `full`.
[[nodiscard]] bool parse_date_length(std::string_view text, DateLength& length) noexcept;

[[nodiscard]] std::string format_number(const NumberStyle& style, std::string_view locale,
                                        double value);

// `seconds` since the Unix epoch, rendered in UTC. False when out of the supported range (years
// 0001 to 9999) or not finite.
[[nodiscard]] bool format_date_time(const DateTimeStyle& style, std::string_view locale,
                                    double seconds, std::string& out);

} // namespace tessera::appfw::message_format_detail
