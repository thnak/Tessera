// SPDX-License-Identifier: MIT
//
// The integer arithmetic written into packages/tessera-ui/CalendarRow.tsx (the ISO 8601 week number
// of a row's Thursday), CalendarMonth.tsx and Calendar.tsx (the month index `year * 12 + month -
// 1`) and DatePicker.tsx (the typed `yyyy-mm-dd` check) is a pure-expression copy that cannot call
// C++. This test repeats those expressions with the same integer and floor operations and proves
// them against tessera::time::DateOnly over 1900-2200 for all seven first weekdays. It also
// exercises the today-relative preset recipe of docs/specs/components/DatePicker.md section 3.

#include "tessera/time/civil.hpp"
#include "tessera/time/date_only.hpp"
#include "time_test_support.hpp"

#include <cmath>
#include <cstdint>
#include <string>

namespace {

using tessera::time::DateOnly;
using tessera::time_test::expect;

int floor_div(int a, int b) {
    return static_cast<int>(std::floor(static_cast<double>(a) / static_cast<double>(b)));
}

int tsx_mod(int x, int n) {
    return x - n * floor_div(x, n);
}

bool tsx_leap(int y) {
    return (tsx_mod(y, 4) == 0 && tsx_mod(y, 100) != 0) || tsx_mod(y, 400) == 0;
}

// CalendarMonth.tsx: dow (weekday of the 1st, Sunday = 0), by Zeller's congruence.
int tsx_weekday_of_first(int y, int m) {
    const int zm = m < 3 ? m + 12 : m;
    const int zy = m < 3 ? y - 1 : y;
    const int zj = floor_div(zy, 100);
    const int zk = zy - 100 * zj;
    const int zs =
        1 + floor_div(13 * (zm + 1), 5) + zk + floor_div(zk, 4) + floor_div(zj, 4) + 5 * zj;
    return tsx_mod(tsx_mod(zs, 7) + 6, 7);
}

// CalendarRow.tsx: the ISO week of the Thursday cell of week row `row`.
int tsx_week_number(int y, int m, int first_day, int row, int lead) {
    const int thu_col = 11 - first_day - 7 * floor_div(11 - first_day, 7);
    const int thu_off = row * 7 + thu_col - lead + 1;
    const bool leap = tsx_leap(y);
    const bool prev_leap = tsx_leap(y - 1);
    const int raw = floor_div(367 * m - 362, 12) + (m > 2 ? (leap ? -1 : -2) : 0) + thu_off;
    const int year_days = leap ? 366 : 365;
    const int doy = raw < 1           ? raw + (prev_leap ? 366 : 365)
                    : raw > year_days ? raw - year_days
                                      : raw;
    return floor_div(doy + 6, 7);
}

int reference_weekday(std::int64_t days) {
    return static_cast<int>(((days % 7) + 7 + 4) % 7); // 1970-01-01 was a Thursday
}

// The reference ISO week: the week number of the Thursday of the date's Monday-based week.
int iso_week_of_thursday(std::int64_t thursday_days) {
    const auto date = DateOnly::from_days_since_epoch(thursday_days);
    const std::int64_t jan1 = tessera::time::days_from_civil(date->year(), 1, 1);
    return static_cast<int>((thursday_days - jan1) / 7) + 1;
}

void week_numbers_match_iso() {
    for (int y = 1900; y <= 2200; ++y) {
        for (int m = 1; m <= 12; ++m) {
            const std::int64_t first_days = tessera::time::days_from_civil(y, m, 1);
            const int dow = tsx_weekday_of_first(y, m);
            for (int first_day = 0; first_day <= 6; ++first_day) {
                const int lead = tsx_mod(dow - first_day + 7, 7);
                const int dim = tessera::time::days_in_month(y, m);
                const int rows = (lead + dim + 6) / 7;
                for (int row = 0; row < rows; ++row) {
                    const int thu_col = tsx_mod(11 - first_day, 7);
                    const int thu_off = row * 7 + thu_col - lead + 1;
                    const std::int64_t thursday = first_days + thu_off - 1;
                    expect(reference_weekday(thursday) == 4, "the Thursday column is a Thursday");
                    expect(tsx_week_number(y, m, first_day, row, lead) ==
                               iso_week_of_thursday(thursday),
                           "the row week number is the ISO week of its Thursday");
                }
            }
        }
    }
}

void known_week_numbers() {
    // 2021-01-03 (Sunday) belongs to ISO week 53 of 2020; 2024-12-30 to week 1 of 2025.
    const int lead_2021 = tsx_mod(tsx_weekday_of_first(2021, 1) - 1 + 7, 7); // Monday first
    expect(tsx_week_number(2021, 1, 1, 0, lead_2021) == 53, "the row of 2021-01-01 is week 53");
    const int lead_2024 = tsx_mod(tsx_weekday_of_first(2024, 12) - 1 + 7, 7);
    expect(tsx_week_number(2024, 12, 1, 5, lead_2024) == 1, "the row of 2024-12-30 is week 1");
}

void month_index_round_trip() {
    for (int y = 1900; y <= 2200; ++y) {
        for (int m = 1; m <= 12; ++m) {
            const int idx = y * 12 + m - 1;
            const int back_y = floor_div(idx, 12);
            const int back_m = idx - 12 * back_y + 1;
            expect(back_y == y && back_m == m, "the month index round trips");
            expect(floor_div(idx + 1, 12) * 12 + (idx + 1 - 12 * floor_div(idx + 1, 12)) == idx + 1,
                   "the next month index is idx + 1");
        }
    }
}

// DatePicker.tsx: the typed text is the eight digits yyyymmdd read whole by parseIntOr; the length,
// month and day (with leap years) are then checked.
int typed_key(const std::string& raw) {
    std::size_t b = 0;
    std::size_t e = raw.size();
    while (b < e && raw[b] == ' ') {
        ++b;
    }
    while (e > b && raw[e - 1] == ' ') {
        --e;
    }
    const std::string text = raw.substr(b, e - b);
    std::size_t at = 0;
    bool neg = false;
    if (at < text.size() && (text[at] == '+' || text[at] == '-')) {
        neg = text[at] == '-';
        ++at;
    }
    int key = 0;
    bool ok = at < text.size();
    for (std::size_t i = at; i < text.size(); ++i) {
        ok = ok && text[i] >= '0' && text[i] <= '9';
        key = key * 10 + (text[i] - '0');
    }
    key = ok ? (neg ? -key : key) : 0;
    const int ty = floor_div(key, 10000);
    const int tm = floor_div(key - 10000 * ty, 100);
    const int td = key - 10000 * ty - 100 * tm;
    const int tdim = tm == 2                                       ? (tsx_leap(ty) ? 29 : 28)
                     : (tm == 4 || tm == 6 || tm == 9 || tm == 11) ? 30
                                                                   : 31;
    const bool shaped =
        text.size() == 8 && ty >= 1000 && tm >= 1 && tm <= 12 && td >= 1 && td <= tdim;
    return shaped ? key : 0;
}

void typed_dates() {
    expect(typed_key("20261208") == 20261208, "a compact date parses");
    expect(typed_key(" 20240229 ") == 20240229, "a leap day parses, spaces trimmed");
    expect(typed_key("20260229") == 0, "a non-leap 29 February is rejected");
    expect(typed_key("21000229") == 0, "2100 is not a leap year");
    expect(typed_key("20000229") == 20000229, "2000 is a leap year");
    expect(typed_key("20261301") == 0, "month 13 is rejected");
    expect(typed_key("2026128") == 0, "seven digits are rejected");
    expect(typed_key("+2026120") == 0, "a signed text is rejected");
    expect(typed_key("2026-12-08") == 0, "separators are rejected");
    expect(typed_key("") == 0, "empty text is not a date");
    const int key = typed_key("20261208");
    const auto date = DateOnly::make(key / 10000, key / 100 % 100, key % 100);
    expect(date.has_value() && date->day() == 8, "the key converts with DateOnly::make");
}

// The preset recipe of DatePicker.md: today-relative keys from the app's own clock value.
int key_of(const DateOnly& date) {
    return date.year() * 10000 + date.month() * 100 + date.day();
}

int plus_days_key(int today_key, int days) {
    const auto today = DateOnly::make(today_key / 10000, today_key / 100 % 100, today_key % 100);
    const auto shifted = DateOnly::from_days_since_epoch(today->days_since_epoch() + days);
    return key_of(*shifted);
}

void preset_recipe() {
    expect(plus_days_key(20261208, 0) == 20261208, "Today");
    expect(plus_days_key(20261208, 1) == 20261209, "Tomorrow");
    expect(plus_days_key(20261208, 7) == 20261215, "In a week");
    expect(plus_days_key(20261228, 7) == 20270104, "a preset crosses the year");
    expect(plus_days_key(20240228, 1) == 20240229, "a preset lands on a leap day");
    expect(plus_days_key(20260301, -1) == 20260228, "a preset goes back across a month");
}

} // namespace

int main() {
    week_numbers_match_iso();
    known_week_numbers();
    month_index_round_trip();
    typed_dates();
    preset_recipe();
    return tessera::time_test::g_failures == 0 ? 0 : 1;
}
