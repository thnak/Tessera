// SPDX-License-Identifier: MIT
//
// Strict ISO 8601 parsing and formatting: exact round trips, every error code with its byte
// position.

#include "tessera/time/iso8601.hpp"
#include "time_test_support.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <variant>

namespace {

using namespace tessera::time;
using tessera::time_test::expect;

bool fails(const std::expected<Instant, TimeError>& result, TimeErrorCode code, std::size_t pos) {
    return !result && result.error() == TimeError{code, pos};
}

bool parse_fails(std::string_view text, TimeErrorCode code, std::size_t pos) {
    return fails(parse_instant(text), code, pos);
}

void absolute_values() {
    const auto value = parse_date_time_offset("2026-12-08T10:00:00+07:00");
    expect(value && value->instant().micros() == 1796698800000000 && value->offset_minutes() == 420,
           "offset text keeps the written offset and the exact instant");
    const auto zulu = parse_instant("2026-12-08T03:00:00Z");
    expect(zulu && zulu->micros() == 1796698800000000, "Z and +07:00 name the same instant");
    const auto minutes_only = parse_instant("2026-12-08T10:00+07:00");
    expect(minutes_only && *minutes_only == *zulu, "seconds are optional");
    const auto fraction = parse_instant("1970-01-01T00:00:00.000001Z");
    expect(fraction && fraction->micros() == 1, "a microsecond");
    const auto before = parse_instant("1969-12-31T23:59:59.999999Z");
    expect(before && before->micros() == -1, "one microsecond before the epoch");
    const auto trailing_zeros = parse_instant("1970-01-01T00:00:00.1234560Z");
    expect(trailing_zeros && trailing_zeros->micros() == 123'456, "zero digits past the sixth");
    const auto short_fraction = parse_instant("1970-01-01T00:00:01.5Z");
    expect(short_fraction && short_fraction->micros() == 1'500'000, "short fraction scales");
    const auto negative = parse_date_time_offset("2026-12-08T00:00:00-03:30");
    expect(negative && negative->offset_minutes() == -210 &&
               negative->instant() == tessera::time_test::utc(2026, 12, 8, 3, 30),
           "a negative offset");
    const auto leap = parse_instant("2024-02-29T00:00:00Z");
    expect(leap && *leap == tessera::time_test::utc(2024, 2, 29), "a leap day");
}

void kinds_of_value() {
    const auto absolute = parse_time_value("2026-12-08T03:00:00Z");
    expect(absolute && std::holds_alternative<DateTimeOffset>(*absolute), "an offset is absolute");
    const auto local = parse_time_value("2026-12-08T10:00:00");
    expect(local && std::holds_alternative<LocalDateTime>(*local) &&
               std::get<LocalDateTime>(*local).hour() == 10,
           "no offset is a wall clock");
    const auto date_only = parse_time_value("2026-12-08");
    expect(date_only && std::holds_alternative<LocalDateTime>(*date_only) &&
               std::get<LocalDateTime>(*date_only).micros_of_day() == 0,
           "a date alone is local midnight");
    expect(parse_date("2026-12-08") == *DateOnly::make(2026, 12, 8), "parse_date");
    expect(parse_local_date_time("2026-12-08T10:00:00.25") ==
               *LocalDateTime::make(2026, 12, 8, 10, 0, 0, 250'000),
           "parse_local_date_time");
}

void expanded_years() {
    expect(parse_instant("+010000-01-01T00:00:00Z") ==
               Instant::from_micros(days_from_civil(10000, 1, 1) * kMicrosPerDay),
           "expanded year 10000");
    expect(parse_instant("-000001-12-31T00:00:00Z") ==
               Instant::from_micros(days_from_civil(-1, 12, 31) * kMicrosPerDay),
           "expanded year -1");
    expect(parse_instant("+002026-12-08T03:00:00Z") == parse_instant("2026-12-08T03:00:00Z"),
           "an expanded form of an ordinary year is accepted");
    expect(parse_date("0000-02-29") == *DateOnly::make(0, 2, 29), "year 0000 is a leap year");
}

void round_trips() {
    const char* const canonical[] = {
        "2026-12-08T03:00:00Z",           "2026-12-08T10:00:00+07:00",
        "1969-12-31T23:59:59.999999Z",    "0000-01-01T00:00:00Z",
        "9999-12-31T23:59:59Z",           "+010000-01-01T00:00:00Z",
        "-000001-12-31T23:59:59.5-05:30", "-279999-01-01T00:00:00Z",
        "+279999-12-31T23:59:59.000001Z", "2024-02-29T12:34:56.789+14:00",
    };
    for (const char* text : canonical) {
        const auto parsed = parse_date_time_offset(text);
        expect(parsed.has_value(), text);
        if (parsed) {
            const auto formatted = format_date_time_offset(*parsed);
            expect(formatted && *formatted == text, text);
        }
    }
    expect(format_local_date_time(*LocalDateTime::make(2026, 12, 8, 10)) == "2026-12-08T10:00:00",
           "local format");
    expect(format_date(*DateOnly::make(5, 1, 2)) == "0005-01-02", "date is zero padded");
    expect(format_date(*DateOnly::make(-5, 1, 2)) == "-000005-01-02", "negative year is expanded");
    expect(format_instant(Instant::calendar_min()) == "-279999-01-01T00:00:00Z",
           "calendar_min formats");
    expect(!format_instant(Instant::max()) &&
               format_instant(Instant::max()).error().code == TimeErrorCode::YearRange,
           "an instant beyond the calendar range has no ISO form");

    // A deterministic sweep: parse(format(x)) == x over the whole calendar range.
    std::uint64_t state = 0x9E3779B97F4A7C15ULL;
    bool sweep_ok = true;
    const auto limit = static_cast<std::uint64_t>(Instant::calendar_max().micros());
    for (int i = 0; i < 2000; ++i) {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        const auto magnitude = static_cast<std::int64_t>(state % limit);
        const std::int64_t micros = (state >> 63) != 0U ? -magnitude : magnitude;
        const auto text = format_instant(Instant::from_micros(micros));
        sweep_ok = sweep_ok && text && parse_instant(*text) == Instant::from_micros(micros);
    }
    expect(sweep_ok, "format then parse is the identity over the calendar range");
}

void errors_have_positions() {
    expect(parse_fails("", TimeErrorCode::Empty, 0), "empty");
    expect(parse_fails("2026-13-08T00:00:00Z", TimeErrorCode::FieldRange, 5), "month 13");
    expect(parse_fails("2026-00-08T00:00:00Z", TimeErrorCode::FieldRange, 5), "month 00");
    expect(parse_fails("2026-02-30T00:00:00Z", TimeErrorCode::DayOfMonth, 8), "February 30");
    expect(parse_fails("2023-02-29T00:00:00Z", TimeErrorCode::DayOfMonth, 8), "not a leap year");
    expect(parse_fails("2026-12-08T24:00:00Z", TimeErrorCode::FieldRange, 11), "hour 24");
    expect(parse_fails("2026-12-08T10:60:00Z", TimeErrorCode::FieldRange, 14), "minute 60");
    expect(parse_fails("2026-12-08T10:00:60Z", TimeErrorCode::FieldRange, 17), "no leap second");
    expect(parse_fails("2026-12-08 10:00:00Z", TimeErrorCode::TrailingCharacters, 10),
           "a space is not the separator");
    expect(parse_fails("2026-12-08t10:00:00Z", TimeErrorCode::TrailingCharacters, 10),
           "lowercase t");
    expect(parse_fails("2026-12-08T10:00:00z", TimeErrorCode::UnexpectedCharacter, 19),
           "lowercase z");
    expect(parse_fails("2026-12-08T10:00:00+24:00", TimeErrorCode::OffsetRange, 20), "offset 24h");
    expect(parse_fails("2026-12-08T10:00:00+07:60", TimeErrorCode::OffsetRange, 20), "offset 60m");
    expect(parse_fails("2026-12-08T10:00:00+0700", TimeErrorCode::UnexpectedCharacter, 22),
           "an offset needs the colon");
    expect(parse_fails("2026-12-08T10:00:00Zx", TimeErrorCode::TrailingCharacters, 20), "trailing");
    expect(parse_fails("2026-12-08T10:0", TimeErrorCode::UnexpectedEnd, 15), "ends in a field");
    expect(parse_fails("2026-12-08T10:00:00.", TimeErrorCode::UnexpectedEnd, 20), "bare dot");
    expect(parse_fails("2026-12-08T10:00:00,5Z", TimeErrorCode::UnexpectedCharacter, 19),
           "a comma fraction is rejected");
    expect(parse_fails("2026-12-08T10:00:00.1234567Z", TimeErrorCode::FractionPrecision, 26),
           "a seventh non-zero digit would need rounding");
    expect(parse_fails("2026-12-08T10:00:00.0000000000Z", TimeErrorCode::FractionPrecision, 29),
           "ten fraction digits");
    expect(parse_fails("26-12-08T00:00:00Z", TimeErrorCode::UnexpectedCharacter, 2), "short year");
    expect(parse_fails("2026/12/08T00:00:00Z", TimeErrorCode::UnexpectedCharacter, 4), "slashes");
    expect(parse_fails("-000000-01-01T00:00:00Z", TimeErrorCode::YearRange, 0), "year -000000");
    expect(parse_fails("+280001-01-01T00:00:00Z", TimeErrorCode::YearRange, 0), "past kMaxYear");
    expect(parse_fails("+28000-01-01T00:00:00Z", TimeErrorCode::UnexpectedCharacter, 6),
           "expanded years have six digits");
    expect(parse_fails("2026-12-08T1x:00:00Z", TimeErrorCode::UnexpectedCharacter, 12), "letter");

    expect(parse_local_date_time("2026-12-08T10:00:00Z").error() ==
               TimeError{TimeErrorCode::TrailingCharacters, 19},
           "a wall clock must not carry an offset");
    expect(parse_local_date_time("2026-12-08").error() ==
               TimeError{TimeErrorCode::UnexpectedEnd, 10},
           "a wall clock needs a time");
    expect(parse_date_time_offset("2026-12-08T10:00:00").error() ==
               TimeError{TimeErrorCode::UnexpectedEnd, 19},
           "an absolute value needs an offset");
    expect(parse_date("2026-12-08T10:00").error() ==
               TimeError{TimeErrorCode::TrailingCharacters, 10},
           "a date alone");
}

void utc_offsets() {
    expect(parse_utc_offset("+07:00") == 420 && parse_utc_offset("-03:30") == -210 &&
               parse_utc_offset("Z") == 0 && parse_utc_offset("-00:00") == 0,
           "offsets");
    expect(!parse_utc_offset("+7:00") && !parse_utc_offset("") && !parse_utc_offset("+07:00x") &&
               parse_utc_offset("+24:00").error().code == TimeErrorCode::OffsetRange,
           "bad offsets");
    expect(format_utc_offset(420) == "+07:00" && format_utc_offset(-210) == "-03:30" &&
               format_utc_offset(0) == "Z" && format_utc_offset(1439) == "+23:59",
           "offset format");
    expect(time_error_name(TimeErrorCode::FieldRange) == "field_range" &&
               time_error_name(TimeErrorCode::ZoneUnavailable) == "zone_unavailable",
           "error names");
}

} // namespace

int main() {
    absolute_values();
    kinds_of_value();
    expanded_years();
    round_trips();
    errors_have_positions();
    utc_offsets();
    return tessera::time_test::finish("time_iso8601");
}
