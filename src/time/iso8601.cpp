// SPDX-License-Identifier: MIT

#include "tessera/time/civil.hpp"
#include "tessera/time/iso8601.hpp"

#include <cstddef>
#include <cstdint>

namespace tessera::time {
namespace {

using Error = std::unexpected<TimeError>;

Error fail(TimeErrorCode code, std::size_t position) {
    return Error(TimeError{code, position});
}

struct Cursor {
    std::string_view text;
    std::size_t pos = 0;

    [[nodiscard]] bool at_end() const noexcept {
        return pos >= text.size();
    }
    [[nodiscard]] char peek() const noexcept {
        return text[pos];
    }
};

bool is_digit(char c) noexcept {
    return c >= '0' && c <= '9';
}

// Exactly `count` ASCII digits.
std::expected<std::int64_t, TimeError> digits(Cursor& c, int count) {
    std::int64_t value = 0;
    for (int i = 0; i < count; ++i) {
        if (c.at_end()) {
            return fail(TimeErrorCode::UnexpectedEnd, c.pos);
        }
        if (!is_digit(c.peek())) {
            return fail(TimeErrorCode::UnexpectedCharacter, c.pos);
        }
        value = value * 10 + (c.peek() - '0');
        ++c.pos;
    }
    return value;
}

std::expected<void, TimeError> expect_char(Cursor& c, char want) {
    if (c.at_end()) {
        return fail(TimeErrorCode::UnexpectedEnd, c.pos);
    }
    if (c.peek() != want) {
        return fail(TimeErrorCode::UnexpectedCharacter, c.pos);
    }
    ++c.pos;
    return {};
}

std::expected<std::int64_t, TimeError> parse_year(Cursor& c) {
    const std::size_t start = c.pos;
    if (c.at_end()) {
        return fail(start == 0 ? TimeErrorCode::Empty : TimeErrorCode::UnexpectedEnd, start);
    }
    std::int64_t year = 0;
    if (c.peek() == '+' || c.peek() == '-') {
        const bool negative = c.peek() == '-';
        ++c.pos;
        const auto value = digits(c, 6);
        if (!value) {
            return std::unexpected(value.error());
        }
        if (negative && *value == 0) {
            return fail(TimeErrorCode::YearRange, start);
        }
        year = negative ? -*value : *value;
    } else {
        const auto value = digits(c, 4);
        if (!value) {
            return std::unexpected(value.error());
        }
        year = *value;
    }
    if (year < kMinYear || year > kMaxYear) {
        return fail(TimeErrorCode::YearRange, start);
    }
    return year;
}

std::expected<int, TimeError> parse_offset_minutes(Cursor& c) {
    if (c.at_end()) {
        return fail(TimeErrorCode::UnexpectedEnd, c.pos);
    }
    if (c.peek() == 'Z') {
        ++c.pos;
        return 0;
    }
    if (c.peek() != '+' && c.peek() != '-') {
        return fail(TimeErrorCode::UnexpectedCharacter, c.pos);
    }
    const bool negative = c.peek() == '-';
    ++c.pos;
    const std::size_t hours_pos = c.pos;
    const auto hours = digits(c, 2);
    if (!hours) {
        return std::unexpected(hours.error());
    }
    if (auto colon = expect_char(c, ':'); !colon) {
        return std::unexpected(colon.error());
    }
    const auto minutes = digits(c, 2);
    if (!minutes) {
        return std::unexpected(minutes.error());
    }
    if (*hours > 23 || *minutes > 59) {
        return fail(TimeErrorCode::OffsetRange, hours_pos);
    }
    const int total = static_cast<int>(*hours * 60 + *minutes);
    return negative ? -total : total;
}

struct Parsed {
    DateOnly date;
    bool has_time = false;
    std::int64_t micros_of_day = 0;
    bool has_offset = false;
    int offset_minutes = 0;
    std::size_t offset_pos = 0;
};

// The fraction after the '.', as microseconds.
std::expected<std::int64_t, TimeError> parse_fraction(Cursor& c) {
    std::int64_t micros = 0;
    int count = 0;
    while (!c.at_end() && is_digit(c.peek())) {
        const int digit = c.peek() - '0';
        if (count < 6) {
            micros = micros * 10 + digit;
        } else if (digit != 0 || count >= 9) {
            return fail(TimeErrorCode::FractionPrecision, c.pos);
        }
        ++count;
        ++c.pos;
    }
    if (count == 0) {
        return fail(c.at_end() ? TimeErrorCode::UnexpectedEnd : TimeErrorCode::UnexpectedCharacter,
                    c.pos);
    }
    for (int i = count; i < 6; ++i) {
        micros *= 10;
    }
    return micros;
}

std::expected<Parsed, TimeError> parse_time_of_day(Cursor& c, Parsed out) {
    const std::size_t hour_pos = c.pos;
    const auto hour = digits(c, 2);
    if (!hour) {
        return std::unexpected(hour.error());
    }
    if (auto colon = expect_char(c, ':'); !colon) {
        return std::unexpected(colon.error());
    }
    const std::size_t minute_pos = c.pos;
    const auto minute = digits(c, 2);
    if (!minute) {
        return std::unexpected(minute.error());
    }
    if (*hour > 23) {
        return fail(TimeErrorCode::FieldRange, hour_pos);
    }
    if (*minute > 59) {
        return fail(TimeErrorCode::FieldRange, minute_pos);
    }
    std::int64_t second = 0;
    std::int64_t micros = 0;
    if (!c.at_end() && c.peek() == ':') {
        ++c.pos;
        const std::size_t second_pos = c.pos;
        const auto value = digits(c, 2);
        if (!value) {
            return std::unexpected(value.error());
        }
        if (*value > 59) {
            return fail(TimeErrorCode::FieldRange, second_pos);
        }
        second = *value;
        if (!c.at_end() && c.peek() == '.') {
            ++c.pos;
            const auto fraction = parse_fraction(c);
            if (!fraction) {
                return std::unexpected(fraction.error());
            }
            micros = *fraction;
        }
    }
    out.has_time = true;
    out.micros_of_day =
        *hour * kMicrosPerHour + *minute * kMicrosPerMinute + second * kMicrosPerSecond + micros;
    return out;
}

std::expected<Parsed, TimeError> parse_any(std::string_view text) {
    if (text.empty()) {
        return fail(TimeErrorCode::Empty, 0);
    }
    Cursor c{text, 0};
    const auto year = parse_year(c);
    if (!year) {
        return std::unexpected(year.error());
    }
    if (auto dash = expect_char(c, '-'); !dash) {
        return std::unexpected(dash.error());
    }
    const std::size_t month_pos = c.pos;
    const auto month = digits(c, 2);
    if (!month) {
        return std::unexpected(month.error());
    }
    if (*month < 1 || *month > 12) {
        return fail(TimeErrorCode::FieldRange, month_pos);
    }
    if (auto dash = expect_char(c, '-'); !dash) {
        return std::unexpected(dash.error());
    }
    const std::size_t day_pos = c.pos;
    const auto day = digits(c, 2);
    if (!day) {
        return std::unexpected(day.error());
    }
    const auto date = DateOnly::make(*year, static_cast<int>(*month), static_cast<int>(*day));
    if (!date) {
        return fail(TimeErrorCode::DayOfMonth, day_pos);
    }
    Parsed out;
    out.date = *date;
    if (c.at_end()) {
        return out;
    }
    if (c.peek() == 'T') {
        ++c.pos;
        auto timed = parse_time_of_day(c, out);
        if (!timed) {
            return timed;
        }
        out = *timed;
        if (!c.at_end()) {
            out.offset_pos = c.pos;
            const auto offset = parse_offset_minutes(c);
            if (!offset) {
                return std::unexpected(offset.error());
            }
            out.has_offset = true;
            out.offset_minutes = *offset;
        }
    }
    if (!c.at_end()) {
        return fail(TimeErrorCode::TrailingCharacters, c.pos);
    }
    return out;
}

LocalDateTime local_of(const Parsed& parsed) {
    const std::int64_t micros =
        parsed.date.days_since_epoch() * kMicrosPerDay + parsed.micros_of_day;
    // The date is valid and micros_of_day is below one day, so this cannot fail.
    return *LocalDateTime::from_local_micros(micros);
}

std::expected<DateTimeOffset, TimeError> absolute_of(const Parsed& parsed) {
    const auto value = DateTimeOffset::from_local(local_of(parsed), parsed.offset_minutes);
    if (!value) {
        return fail(TimeErrorCode::Overflow, 0);
    }
    return *value;
}

void append_padded(std::string& out, std::int64_t value, int width) {
    std::string digits_text;
    do {
        digits_text.insert(digits_text.begin(), static_cast<char>('0' + value % 10));
        value /= 10;
    } while (value > 0);
    for (int i = static_cast<int>(digits_text.size()); i < width; ++i) {
        out.push_back('0');
    }
    out += digits_text;
}

void append_year(std::string& out, std::int64_t year) {
    if (year >= 0 && year <= 9999) {
        append_padded(out, year, 4);
        return;
    }
    out.push_back(year < 0 ? '-' : '+');
    append_padded(out, year < 0 ? -year : year, 6);
}

} // namespace

std::expected<DateOnly, TimeError> parse_date(std::string_view text) {
    const auto parsed = parse_any(text);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    if (parsed->has_time) {
        return fail(TimeErrorCode::TrailingCharacters, 10);
    }
    return parsed->date;
}

std::expected<LocalDateTime, TimeError> parse_local_date_time(std::string_view text) {
    const auto parsed = parse_any(text);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    if (!parsed->has_time) {
        return fail(TimeErrorCode::UnexpectedEnd, text.size());
    }
    if (parsed->has_offset) {
        return fail(TimeErrorCode::TrailingCharacters, parsed->offset_pos);
    }
    return local_of(*parsed);
}

std::expected<DateTimeOffset, TimeError> parse_date_time_offset(std::string_view text) {
    const auto parsed = parse_any(text);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    if (!parsed->has_time || !parsed->has_offset) {
        return fail(TimeErrorCode::UnexpectedEnd, text.size());
    }
    return absolute_of(*parsed);
}

std::expected<Instant, TimeError> parse_instant(std::string_view text) {
    const auto value = parse_date_time_offset(text);
    if (!value) {
        return std::unexpected(value.error());
    }
    return value->instant();
}

std::expected<TimeValue, TimeError> parse_time_value(std::string_view text) {
    const auto parsed = parse_any(text);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    if (parsed->has_offset) {
        const auto value = absolute_of(*parsed);
        if (!value) {
            return std::unexpected(value.error());
        }
        return TimeValue(*value);
    }
    return TimeValue(local_of(*parsed));
}

std::expected<int, TimeError> parse_utc_offset(std::string_view text) {
    if (text.empty()) {
        return fail(TimeErrorCode::Empty, 0);
    }
    Cursor c{text, 0};
    const auto minutes = parse_offset_minutes(c);
    if (!minutes) {
        return minutes;
    }
    if (!c.at_end()) {
        return fail(TimeErrorCode::TrailingCharacters, c.pos);
    }
    return minutes;
}

std::string format_date(const DateOnly& date) {
    std::string out;
    append_year(out, date.year());
    out.push_back('-');
    append_padded(out, date.month(), 2);
    out.push_back('-');
    append_padded(out, date.day(), 2);
    return out;
}

std::string format_local_date_time(const LocalDateTime& value) {
    std::string out = format_date(value.date());
    out.push_back('T');
    append_padded(out, value.hour(), 2);
    out.push_back(':');
    append_padded(out, value.minute(), 2);
    out.push_back(':');
    append_padded(out, value.second(), 2);
    if (const int micros = value.microsecond(); micros != 0) {
        std::string fraction;
        append_padded(fraction, micros, 6);
        while (fraction.back() == '0') {
            fraction.pop_back();
        }
        out.push_back('.');
        out += fraction;
    }
    return out;
}

std::string format_utc_offset(int offset_minutes) {
    if (offset_minutes == 0) {
        return "Z";
    }
    std::string out;
    out.push_back(offset_minutes < 0 ? '-' : '+');
    const int magnitude = offset_minutes < 0 ? -offset_minutes : offset_minutes;
    append_padded(out, magnitude / 60, 2);
    out.push_back(':');
    append_padded(out, magnitude % 60, 2);
    return out;
}

std::expected<std::string, TimeError> format_date_time_offset(const DateTimeOffset& value) {
    const auto local = value.local();
    if (!local) {
        return fail(TimeErrorCode::YearRange, 0);
    }
    return format_local_date_time(*local) + format_utc_offset(value.offset_minutes());
}

std::expected<std::string, TimeError> format_instant(Instant instant) {
    return format_date_time_offset(DateTimeOffset::from_utc(instant));
}

} // namespace tessera::time
