// SPDX-License-Identifier: MIT
//
// TimeZone: Utc and fixed offsets, the zone provider seam, civil-to-instant gap and overlap
// policies (tested with a fake provider that has a DST rule), and the unavailable named-zone
// database.

#include "tessera/time/time_zone.hpp"
#include "tessera/time/zone_database.hpp"
#include "time_test_support.hpp"

#include <cstdint>

namespace {

using namespace tessera::time;
using tessera::time_test::expect;
using tessera::time_test::FakeDstProvider;
using tessera::time_test::FakeStepProvider;
using tessera::time_test::utc;

LocalDateTime local(int year, int month, int day, int hour = 0, int minute = 0, int second = 0,
                    int micro = 0) {
    return *LocalDateTime::make(year, month, day, hour, minute, second, micro);
}

void utc_and_fixed() {
    const TimeZone utc_zone = TimeZone::utc();
    expect(utc_zone.kind() == TimeZone::Kind::Utc && utc_zone.has_constant_offset(), "utc");
    const auto plus7 = TimeZone::fixed_offset(7 * 3600);
    expect(plus7 && plus7->kind() == TimeZone::Kind::FixedOffset, "fixed offset");
    expect(TimeZone::fixed_offset(0)->kind() == TimeZone::Kind::Utc, "offset 0 is utc");
    expect(!TimeZone::fixed_offset(86'400) && !TimeZone::fixed_offset(-86'400) &&
               TimeZone::fixed_offset(86'399) && TimeZone::fixed_offset(-86'399),
           "the offset is below one day");
    const auto at = utc(2026, 12, 8, 3);
    expect(plus7->to_local(at) == local(2026, 12, 8, 10) &&
               utc_zone.to_local(at) == local(2026, 12, 8, 3),
           "to_local");
    const auto back = plus7->to_instant(local(2026, 12, 8, 10));
    expect(back && back->instant == at && back->kind == CivilKind::Unique, "to_instant");
    const auto odd = TimeZone::fixed_offset(5 * 3600 + 45 * 60);
    expect(odd && odd->to_instant(local(2026, 12, 8, 5, 45))->instant == utc(2026, 12, 8),
           "a +05:45 zone");
    expect(!utc_zone.to_local(Instant::max()) && !utc_zone.to_local(Instant::min()) &&
               utc_zone.to_instant(local(kMaxYear, 12, 31)).has_value(),
           "range ends");
}

void provider_offsets() {
    const FakeDstProvider provider;
    const TimeZone zone = TimeZone::provided(provider);
    expect(zone.kind() == TimeZone::Kind::Provided && !zone.has_constant_offset(), "provided");
    expect(zone.offset_seconds_at(utc(2026, 3, 8, 6, 59, 59, 999'999)) == -18000 &&
               zone.offset_seconds_at(utc(2026, 3, 8, 7)) == -14400,
           "spring forward at 07:00Z");
    expect(zone.offset_seconds_at(utc(2026, 11, 1, 5, 59, 59, 999'999)) == -14400 &&
               zone.offset_seconds_at(utc(2026, 11, 1, 6)) == -18000,
           "fall back at 06:00Z");
    expect(zone.offset_seconds_at(utc(2026, 7, 1)) == -14400 &&
               zone.offset_seconds_at(utc(2026, 1, 1)) == -18000,
           "summer and winter");
}

void gap_policy() {
    const FakeDstProvider provider;
    const TimeZone zone = TimeZone::provided(provider);
    const LocalDateTime skipped = local(2026, 3, 8, 2, 30);

    const auto later = zone.to_instant(skipped); // default: gap -> later
    expect(later && later->instant == utc(2026, 3, 8, 7, 30) && later->kind == CivilKind::Gap,
           "gap default is later (03:30 EDT)");
    const auto earlier = zone.to_instant(skipped, {CivilChoice::Earlier, CivilChoice::Earlier});
    expect(earlier && earlier->instant == utc(2026, 3, 8, 6, 30) && earlier->kind == CivilKind::Gap,
           "gap earlier (01:30 EST)");
    const auto rejected = zone.to_instant(skipped, {CivilChoice::Reject, CivilChoice::Earlier});
    expect(!rejected && rejected.error().code == TimeErrorCode::NonexistentLocalTime, "gap reject");
    expect(zone.to_instant(local(2026, 3, 8, 2)).value().kind == CivilKind::Gap,
           "02:00:00 is the first skipped time");
    const auto edge_before = zone.to_instant(local(2026, 3, 8, 1, 59, 59, 999'999));
    expect(edge_before && edge_before->kind == CivilKind::Unique &&
               edge_before->instant == utc(2026, 3, 8, 6, 59, 59, 999'999),
           "the last time before the gap");
    const auto edge_after = zone.to_instant(local(2026, 3, 8, 3));
    expect(edge_after && edge_after->kind == CivilKind::Unique &&
               edge_after->instant == utc(2026, 3, 8, 7),
           "the first time after the gap");
}

void overlap_policy() {
    const FakeDstProvider provider;
    const TimeZone zone = TimeZone::provided(provider);
    const LocalDateTime twice = local(2026, 11, 1, 1, 30);

    const auto first = zone.to_instant(twice); // default: overlap -> earlier
    expect(first && first->instant == utc(2026, 11, 1, 5, 30) && first->kind == CivilKind::Overlap,
           "overlap default is earlier (01:30 EDT)");
    const auto second = zone.to_instant(twice, {CivilChoice::Later, CivilChoice::Later});
    expect(second && second->instant == utc(2026, 11, 1, 6, 30) &&
               second->kind == CivilKind::Overlap,
           "overlap later (01:30 EST)");
    const auto rejected = zone.to_instant(twice, {CivilChoice::Later, CivilChoice::Reject});
    expect(!rejected && rejected.error().code == TimeErrorCode::AmbiguousLocalTime,
           "overlap reject");
    expect(zone.to_instant(local(2026, 11, 1, 0, 59, 59)).value().kind == CivilKind::Unique &&
               zone.to_instant(local(2026, 11, 1, 2)).value().kind == CivilKind::Unique &&
               zone.to_instant(local(2026, 11, 1, 2)).value().instant == utc(2026, 11, 1, 7),
           "times around the repeated hour are unique");
}

// Over a whole year of hourly instants: to_local then to_instant returns the instant, except in the
// repeated hour where the policy picks the earlier of the two.
void provider_round_trip() {
    const FakeDstProvider provider;
    const TimeZone zone = TimeZone::provided(provider);
    int mismatches = 0;
    int overlaps = 0;
    for (std::int64_t i = 0; i < 365 * 24 * 4; ++i) {
        const Instant at =
            Instant::from_micros(utc(2026, 1, 1).micros() + i * 900 * kMicrosPerSecond);
        const auto wall = zone.to_local(at);
        if (!wall) {
            ++mismatches;
            continue;
        }
        const auto back = zone.to_instant(*wall);
        if (!back) {
            ++mismatches;
        } else if (back->kind == CivilKind::Overlap) {
            ++overlaps;
            mismatches += back->instant <= at ? 0 : 1;
        } else if (back->instant != at) {
            ++mismatches;
        }
    }
    expect(mismatches == 0, "to_local then to_instant is the identity outside the overlap");
    expect(overlaps == 8, "the repeated hour is eight quarter hours (two passes)");
}

void step_provider_gap_at_midnight() {
    // A zone whose spring forward skips local midnight: -03:00 until 2026-11-04T03:00Z, then
    // -02:00.
    const FakeStepProvider provider(utc(2026, 11, 4, 3), -10800, -7200);
    const TimeZone zone = TimeZone::provided(provider);
    const auto midnight = zone.to_instant(local(2026, 11, 4));
    expect(midnight && midnight->kind == CivilKind::Gap && midnight->instant == utc(2026, 11, 4, 3),
           "midnight in the gap resolves later (01:00 local)");
    const auto earlier =
        zone.to_instant(local(2026, 11, 4), {CivilChoice::Earlier, CivilChoice::Earlier});
    expect(earlier && earlier->instant == utc(2026, 11, 4, 2), "or earlier (23:00 the day before)");
}

void named_zones_are_unavailable() {
    const UnavailableZoneDatabase unavailable;
    expect(parse_time_zone("utc", nullptr)->kind() == TimeZone::Kind::Utc &&
               parse_time_zone("UTC", nullptr)->kind() == TimeZone::Kind::Utc &&
               parse_time_zone("Z", nullptr)->kind() == TimeZone::Kind::Utc,
           "utc needs no database");
    const auto fixed = parse_time_zone("+07:00", nullptr);
    expect(fixed && fixed->offset_seconds_at(Instant{}) == 25200,
           "a fixed offset needs no database");
    const auto negative = parse_time_zone("-03:30", &unavailable);
    expect(negative && negative->offset_seconds_at(Instant{}) == -12600, "negative offset");

    const TimeError unavailable_error{TimeErrorCode::ZoneUnavailable, 0};
    expect(parse_time_zone("local", nullptr).error() == unavailable_error &&
               parse_time_zone("Asia/Ho_Chi_Minh", nullptr).error() == unavailable_error &&
               parse_time_zone("Asia/Ho_Chi_Minh", &unavailable).error() == unavailable_error &&
               parse_time_zone("local", &unavailable).error() == unavailable_error &&
               unavailable.find("America/New_York").error() == unavailable_error,
           "named and local zones are unavailable without a provider");
    expect(parse_time_zone("", nullptr).error().code == TimeErrorCode::Empty &&
               parse_time_zone("+25:00", nullptr).error().code == TimeErrorCode::OffsetRange,
           "bad ids");

    // A database that does have a zone is used for named ids and local.
    class OneZone final : public ZoneDatabase {
    public:
        explicit OneZone(const ZoneProvider& provider)
            : provider_(provider) {}
        std::expected<TimeZone, TimeError> find(std::string_view id) const override {
            if (id == "Fake/Dst") {
                return TimeZone::provided(provider_);
            }
            return std::unexpected(TimeError{TimeErrorCode::ZoneUnavailable, 0});
        }
        std::expected<TimeZone, TimeError> local() const override {
            return TimeZone::provided(provider_);
        }

    private:
        const ZoneProvider& provider_;
    };
    const FakeDstProvider provider;
    const OneZone database(provider);
    expect(parse_time_zone("Fake/Dst", &database)->kind() == TimeZone::Kind::Provided &&
               parse_time_zone("local", &database)->kind() == TimeZone::Kind::Provided &&
               !parse_time_zone("Fake/Other", &database),
           "a provider-backed database serves named ids and local");
}

void deterministic() {
    const FakeDstProvider provider;
    const TimeZone zone = TimeZone::provided(provider);
    bool same = true;
    for (int i = 0; i < 20; ++i) {
        const auto a = zone.to_instant(local(2026, 3, 8, 2, 30));
        const auto b = zone.to_instant(local(2026, 3, 8, 2, 30));
        same = same && a && b && a->instant == b->instant && a->kind == b->kind;
    }
    expect(same, "the same input gives the same answer every time");
}

} // namespace

int main() {
    utc_and_fixed();
    provider_offsets();
    gap_policy();
    overlap_policy();
    provider_round_trip();
    step_provider_gap_at_midnight();
    named_zones_are_unavailable();
    deterministic();
    return tessera::time_test::finish("time_zone");
}
