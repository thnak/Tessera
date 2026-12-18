// SPDX-License-Identifier: MIT
//
// Locale-aware number and date/time formatting without an ICU data pack (docs/specs/i18n-v1.md
// sections 3 and 8.1; docs/design/message-format.md section 8; issue #1613).
//
// These are the formatting paths a subtree locale scope reads. They reuse the compiled CLDR-subset
// tables the MessageFormat engine already ships (`message_format_number.cpp`,
// `message_format_datetime.cpp`), so a number or date a component formats under a scope and the
// same value inside a `{n, number}` / `{t, date}` message agree byte for byte. Nothing here reads
// an OS locale, links ICU data, or touches a clock.

#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::appfw {

enum class NumberFormatKind : std::uint8_t {
    Decimal,
    Percent,
    Currency,
};

// A fraction digit bound left unset uses the kind's default: 0..3 for decimal, 0..0 for percent,
// and the currency's CLDR fraction digits (2 for USD/EUR, 0 for JPY/KRW/VND/CLP) for currency. A
// bound above 9 is clamped to 9, and the minimum never exceeds the maximum.
struct NumberFormat {
    NumberFormatKind kind = NumberFormatKind::Decimal;
    // ISO 4217 code for `Currency` (three upper-case ASCII letters). A malformed code falls back to
    // `Decimal` rather than producing a half-written currency string.
    std::string_view currency;
    std::optional<std::uint8_t> min_fraction_digits;
    std::optional<std::uint8_t> max_fraction_digits;
    bool grouping = true;
};

enum class DateFormatStyle : std::uint8_t {
    Short,
    Medium,
    Long,
    Full,
};

// `unix_seconds` is rendered in UTC (the only zone the compiled tables carry).
struct DateTimeFormat {
    bool time = false;
    DateFormatStyle style = DateFormatStyle::Medium;
};

enum class FormatErrorCode : std::uint8_t {
    // Non-finite, or outside years 0001 to 9999.
    OutOfRange,
};

[[nodiscard]] constexpr std::string_view format_error_code_name(FormatErrorCode code) noexcept {
    switch (code) {
    case FormatErrorCode::OutOfRange:
        return "out of range";
    }
    return "unknown";
}

struct FormatError {
    FormatErrorCode code = FormatErrorCode::OutOfRange;
    [[nodiscard]] bool operator==(const FormatError&) const noexcept = default;
};

// Formats `value` for `locale` (a normalized or BCP-47 tag; only its language and region select
// separators and currency layout). Never empty, never throws: NaN and infinities have their
// usual spelled-out forms.
[[nodiscard]] std::string format_number(double value, std::string_view locale,
                                        NumberFormat format = {});

// Formats Unix seconds for `locale` in UTC. Out-of-range or non-finite input is a value error,
// never an exception (i18n-v1.md section 8.1).
[[nodiscard]] std::expected<std::string, FormatError>
format_date_time(double unix_seconds, std::string_view locale, DateTimeFormat format = {});

} // namespace tessera::appfw
