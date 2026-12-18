// SPDX-License-Identifier: MIT

// ADR-140 section 3.3 (#1798): UTC civil-time conversions for `Date` and `Intl`. The interpreter
// reads no timezone database and no host zone, so every conversion here is UTC and deterministic.

#include "stdlib_internal.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::eval::detail {
namespace {

constexpr std::int64_t kMsPerDay = 86400000;
constexpr double kMaxTimeMs = 8.64e15;

std::int64_t floor_div(std::int64_t a, std::int64_t b) {
    std::int64_t q = a / b;
    if ((a % b) != 0 && (a < 0) != (b < 0)) {
        --q;
    }
    return q;
}

std::int64_t floor_mod(std::int64_t a, std::int64_t b) {
    std::int64_t r = a % b;
    if (r != 0 && (r < 0) != (b < 0)) {
        r += b;
    }
    return r;
}

// Howard Hinnant's civil-date algorithms, valid across the full ECMAScript time range.
std::int64_t days_from_civil(std::int64_t y, std::int64_t m, std::int64_t d) {
    y -= m <= 2 ? 1 : 0;
    const std::int64_t era = floor_div(y, 400);
    const std::int64_t yoe = y - era * 400;
    const std::int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const std::int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

void civil_from_days(std::int64_t z, std::int64_t& year, unsigned& month, unsigned& day) {
    z += 719468;
    const std::int64_t era = floor_div(z, 146097);
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const std::int64_t y = static_cast<std::int64_t>(yoe) + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    day = doy - (153 * mp + 2) / 5 + 1;
    month = mp + (mp < 10 ? 3 : -9);
    year = y + (month <= 2 ? 1 : 0);
}

bool is_leap(std::int64_t year) {
    return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}

unsigned days_in_month(std::int64_t year, unsigned month) {
    static constexpr unsigned kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month == 2 && is_leap(year)) {
        return 29;
    }
    return kDays[month - 1];
}

void append_padded(std::string& out, std::int64_t value, std::size_t width) {
    std::string digits = std::to_string(value < 0 ? -value : value);
    if (digits.size() < width) {
        out.append(width - digits.size(), '0');
    }
    out.append(digits);
}

std::string_view trimmed_view(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || text.front() == '\n' ||
                             text.front() == '\r')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\n' ||
                             text.back() == '\r')) {
        text.remove_suffix(1);
    }
    return text;
}

bool read_digits(std::string_view text, std::size_t& at, std::size_t count, std::int64_t& out) {
    if (at + count > text.size()) {
        return false;
    }
    std::int64_t value = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const char c = text[at + i];
        if (c < '0' || c > '9') {
            return false;
        }
        value = value * 10 + (c - '0');
    }
    at += count;
    out = value;
    return true;
}

} // namespace

bool date_time_valid(double epoch_ms) noexcept {
    return std::isfinite(epoch_ms) && std::fabs(epoch_ms) <= kMaxTimeMs;
}

double date_time_clip(double epoch_ms) noexcept {
    if (!std::isfinite(epoch_ms) || std::fabs(epoch_ms) > kMaxTimeMs) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    return std::trunc(epoch_ms);
}

DateParts date_split(double epoch_ms) {
    const double clipped = date_time_clip(epoch_ms);
    DateParts parts;
    if (std::isnan(clipped)) {
        parts.year = 0;
        parts.month = 0;
        parts.day = 0;
        parts.hour = 0;
        parts.minute = 0;
        parts.second = 0;
        parts.millisecond = 0;
        parts.weekday = 0;
        return parts;
    }
    const auto total = static_cast<std::int64_t>(clipped);
    const std::int64_t days = floor_div(total, kMsPerDay);
    const std::int64_t rem = total - days * kMsPerDay;
    std::int64_t year = 0;
    unsigned month = 0;
    unsigned day = 0;
    civil_from_days(days, year, month, day);
    parts.year = year;
    parts.month = month;
    parts.day = day;
    parts.hour = static_cast<unsigned>(rem / 3600000);
    parts.minute = static_cast<unsigned>((rem / 60000) % 60);
    parts.second = static_cast<unsigned>((rem / 1000) % 60);
    parts.millisecond = static_cast<unsigned>(rem % 1000);
    parts.weekday = static_cast<unsigned>(floor_mod(days + 4, 7));
    return parts;
}

double date_from_fields(double year, double month, double day, double hour, double minute,
                        double second, double millisecond) {
    if (!std::isfinite(year) || !std::isfinite(month) || !std::isfinite(day) ||
        !std::isfinite(hour) || !std::isfinite(minute) || !std::isfinite(second) ||
        !std::isfinite(millisecond)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (std::fabs(year) > 1e9 || std::fabs(month) > 1e12 || std::fabs(day) > 1e12 ||
        std::fabs(hour) > 1e12 || std::fabs(minute) > 1e12 || std::fabs(second) > 1e12 ||
        std::fabs(millisecond) > 1e12) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    const std::int64_t y = static_cast<std::int64_t>(std::trunc(year));
    const std::int64_t mo = static_cast<std::int64_t>(std::trunc(month));
    const std::int64_t d = static_cast<std::int64_t>(std::trunc(day));
    const std::int64_t h = static_cast<std::int64_t>(std::trunc(hour));
    const std::int64_t mi = static_cast<std::int64_t>(std::trunc(minute));
    const std::int64_t s = static_cast<std::int64_t>(std::trunc(second));
    const std::int64_t ms = static_cast<std::int64_t>(std::trunc(millisecond));
    const std::int64_t normalized_year = (y >= 0 && y <= 99) ? y + 1900 : y;
    const std::int64_t total_months = normalized_year * 12 + (mo - 1);
    const std::int64_t civil_year = floor_div(total_months, 12);
    const unsigned civil_month = static_cast<unsigned>(floor_mod(total_months, 12) + 1);
    const std::int64_t days = days_from_civil(civil_year, civil_month, 1) + (d - 1);
    const double total_ms = static_cast<double>(days) * 86400000.0 +
                            static_cast<double>(h) * 3600000.0 + static_cast<double>(mi) * 60000.0 +
                            static_cast<double>(s) * 1000.0 + static_cast<double>(ms);
    return date_time_clip(total_ms);
}

std::optional<double> date_parse_iso(std::string_view text) {
    const std::string_view body = trimmed_view(text);
    std::size_t at = 0;
    bool negative_year = false;
    std::int64_t year = 0;
    bool extended = false;
    if (at < body.size() && (body[at] == '+' || body[at] == '-')) {
        negative_year = body[at] == '-';
        ++at;
        if (!read_digits(body, at, 6, year)) {
            return std::nullopt;
        }
        extended = true;
        if (negative_year) {
            year = -year;
        }
    } else {
        if (!read_digits(body, at, 4, year)) {
            return std::nullopt;
        }
    }
    (void)extended;
    auto expect = [&](char c) {
        if (at >= body.size() || body[at] != c) {
            return false;
        }
        ++at;
        return true;
    };
    std::int64_t month = 0;
    std::int64_t day = 0;
    if (!expect('-') || !read_digits(body, at, 2, month) || !expect('-') ||
        !read_digits(body, at, 2, day)) {
        return std::nullopt;
    }
    if (month < 1 || month > 12 || day < 1 ||
        day > static_cast<std::int64_t>(days_in_month(year, static_cast<unsigned>(month)))) {
        return std::nullopt;
    }
    std::int64_t hour = 0;
    std::int64_t minute = 0;
    std::int64_t second = 0;
    std::int64_t millisecond = 0;
    if (at < body.size()) {
        if (body[at] != 'T' && body[at] != 't' && body[at] != ' ') {
            return std::nullopt;
        }
        ++at;
        if (!read_digits(body, at, 2, hour) || !expect(':') || !read_digits(body, at, 2, minute)) {
            return std::nullopt;
        }
        if (at < body.size() && body[at] == ':') {
            ++at;
            if (!read_digits(body, at, 2, second)) {
                return std::nullopt;
            }
        }
        if (at < body.size() && body[at] == '.') {
            ++at;
            const std::size_t start = at;
            while (at < body.size() && body[at] >= '0' && body[at] <= '9') {
                ++at;
            }
            if (at == start) {
                return std::nullopt;
            }
            std::size_t digits = 0;
            for (std::size_t i = start; i < at && digits < 3; ++i, ++digits) {
                millisecond = millisecond * 10 + (body[i] - '0');
            }
            while (digits < 3) {
                millisecond *= 10;
                ++digits;
            }
        }
        if (hour > 23 || minute > 59 || second > 59) {
            return std::nullopt;
        }
        int offset_minutes = 0;
        if (at < body.size()) {
            if (body[at] == 'Z' || body[at] == 'z') {
                ++at;
            } else if (body[at] == '+' || body[at] == '-') {
                const bool offset_negative = body[at] == '-';
                ++at;
                std::int64_t offset_hour = 0;
                std::int64_t offset_minute = 0;
                if (!read_digits(body, at, 2, offset_hour)) {
                    return std::nullopt;
                }
                if (at < body.size() && body[at] == ':') {
                    ++at;
                }
                if (at < body.size()) {
                    if (!read_digits(body, at, 2, offset_minute)) {
                        return std::nullopt;
                    }
                }
                if (offset_hour > 23 || offset_minute > 59) {
                    return std::nullopt;
                }
                offset_minutes = static_cast<int>(offset_hour * 60 + offset_minute);
                if (offset_negative) {
                    offset_minutes = -offset_minutes;
                }
            } else {
                return std::nullopt;
            }
        }
        if (at != body.size()) {
            return std::nullopt;
        }
        const std::int64_t days = days_from_civil(year, month, day);
        const double total_ms =
            static_cast<double>(days) * 86400000.0 + static_cast<double>(hour) * 3600000.0 +
            static_cast<double>(minute) * 60000.0 + static_cast<double>(second) * 1000.0 +
            static_cast<double>(millisecond) - static_cast<double>(offset_minutes) * 60000.0;
        if (!date_time_valid(total_ms)) {
            return std::nullopt;
        }
        return std::trunc(total_ms);
    }
    if (at != body.size()) {
        return std::nullopt;
    }
    const std::int64_t days = days_from_civil(year, month, day);
    const double total_ms = static_cast<double>(days) * 86400000.0;
    if (!date_time_valid(total_ms)) {
        return std::nullopt;
    }
    return total_ms;
}

std::expected<std::string, EvalError> date_iso_string(const Value& value) {
    const DateValue* date = value.as_date();
    if (date == nullptr) {
        return fail("TESSERA_IR_EVAL_TYPE", "`toISOString` needs a Date");
    }
    if (!date_time_valid(date->epoch_ms)) {
        return fail("TESSERA_IR_EVAL_RANGE", "`Date` time value is invalid");
    }
    const DateParts parts = date_split(date->epoch_ms);
    std::string out;
    out.reserve(32);
    if (parts.year >= 0 && parts.year <= 9999) {
        append_padded(out, parts.year, 4);
    } else {
        out.push_back(parts.year < 0 ? '-' : '+');
        append_padded(out, parts.year, 6);
    }
    out.push_back('-');
    append_padded(out, parts.month, 2);
    out.push_back('-');
    append_padded(out, parts.day, 2);
    out.push_back('T');
    append_padded(out, parts.hour, 2);
    out.push_back(':');
    append_padded(out, parts.minute, 2);
    out.push_back(':');
    append_padded(out, parts.second, 2);
    out.push_back('.');
    append_padded(out, parts.millisecond, 3);
    out.push_back('Z');
    return out;
}

} // namespace tessera::compiler::eval::detail
