// SPDX-License-Identifier: MIT
//
// The error of every fallible time operation: a stable code and the byte position in the input for
// parse errors (0 when there is no input text).

#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace tessera::time {

enum class TimeErrorCode : std::uint8_t {
    Empty,                // empty input
    UnexpectedCharacter,  // a character the grammar does not allow here
    UnexpectedEnd,        // the input ended inside a field
    TrailingCharacters,   // text after a complete value
    FieldRange,           // month, hour, minute or second out of range
    DayOfMonth,           // the day does not exist in that month
    YearRange,            // outside kMinYear..kMaxYear, or the year -000000
    OffsetRange,          // offset hours above 23 or minutes above 59
    FractionPrecision,    // more than 6 fraction digits with non-zero digits after the sixth
    Overflow,             // the value does not fit an Instant
    ZoneUnavailable,      // no zone provider for this id (named zone or local)
    InvalidZoneId,        // not utc, local, an offset or an id
    NonexistentLocalTime, // spring-forward gap with the reject policy
    AmbiguousLocalTime,   // fall-back overlap with the reject policy
};

struct TimeError {
    TimeErrorCode code = TimeErrorCode::Empty;
    std::size_t position = 0;

    friend constexpr bool operator==(const TimeError&, const TimeError&) noexcept = default;
};

// A stable lowercase name for diagnostics and tests.
[[nodiscard]] std::string_view time_error_name(TimeErrorCode code) noexcept;

} // namespace tessera::time
