// SPDX-License-Identifier: MIT

#include "tessera/time/time_error.hpp"

namespace tessera::time {

std::string_view time_error_name(TimeErrorCode code) noexcept {
    switch (code) {
    case TimeErrorCode::Empty:
        return "empty";
    case TimeErrorCode::UnexpectedCharacter:
        return "unexpected_character";
    case TimeErrorCode::UnexpectedEnd:
        return "unexpected_end";
    case TimeErrorCode::TrailingCharacters:
        return "trailing_characters";
    case TimeErrorCode::FieldRange:
        return "field_range";
    case TimeErrorCode::DayOfMonth:
        return "day_of_month";
    case TimeErrorCode::YearRange:
        return "year_range";
    case TimeErrorCode::OffsetRange:
        return "offset_range";
    case TimeErrorCode::FractionPrecision:
        return "fraction_precision";
    case TimeErrorCode::Overflow:
        return "overflow";
    case TimeErrorCode::ZoneUnavailable:
        return "zone_unavailable";
    case TimeErrorCode::InvalidZoneId:
        return "invalid_zone_id";
    case TimeErrorCode::NonexistentLocalTime:
        return "nonexistent_local_time";
    case TimeErrorCode::AmbiguousLocalTime:
        return "ambiguous_local_time";
    }
    return "unknown";
}

} // namespace tessera::time
