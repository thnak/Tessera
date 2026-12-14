// SPDX-License-Identifier: MIT
//
// The `SensorSampleRing` cases (docs/specs/sensors-v1.md section 7). One component per file: the
// ring's contract is capacity, order, drop accounting and wrap, and nothing here names a back
// end, a clock or a thread beyond the producer/consumer pair the header specifies.

#include "sensor_test_support.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace sensor_test {
namespace {

using appfw::SensorKind;

void case_empty_ring() {
    note_case("empty ring: nothing to drain, peek or report");
    appfw::SensorSampleRing ring(4);
    expect(ring.empty(), "a fresh ring is empty");
    expect(ring.size() == 0, "a fresh ring has size 0");
    expect(ring.capacity() == 4, "capacity is what was asked for");
    expect(ring.dropped() == 0, "nothing dropped yet");
    expect(ring.pushed() == 0, "nothing pushed yet");
    expect(!ring.peek_latest().has_value(), "no latest in an empty ring");
    expect(!ring.peek_oldest().has_value(), "no oldest in an empty ring");

    std::array<appfw::SensorSample, 4> out{};
    expect(ring.drain(out) == 0, "draining an empty ring copies nothing");
}

void case_capacity_zero_clamps_to_one() {
    note_case("capacity 0 clamps to 1 instead of silently dropping everything");
    appfw::SensorSampleRing ring(0);
    expect(ring.capacity() == 1, "capacity 0 becomes 1");
    ring.push(vec_sample(SensorKind::Accelerometer, 1));
    expect(ring.size() == 1, "the one slot holds one sample");
    ring.push(vec_sample(SensorKind::Accelerometer, 2));
    expect(ring.size() == 1, "the one slot still holds one sample");
    expect(ring.dropped() == 1, "the overwrite is counted");
    const std::optional<appfw::SensorSample> latest = ring.peek_latest();
    expect(latest.has_value() && latest->sequence == 2, "the newest sample is the one kept");
}

void case_fifo_order_and_partial_drain() {
    note_case("FIFO order; a short drain span leaves the rest queued");
    appfw::SensorSampleRing ring(8);
    for (std::uint64_t sequence = 1; sequence <= 5; ++sequence) {
        const std::uint64_t returned =
            ring.push(vec_sample(SensorKind::Gyroscope, sequence, static_cast<float>(sequence)));
        expect(returned == sequence, "push returns the stamped sequence");
    }
    expect(ring.size() == 5, "five in");
    const std::optional<appfw::SensorSample> oldest = ring.peek_oldest();
    expect(oldest.has_value() && oldest->sequence == 1, "oldest is the first pushed");
    const std::optional<appfw::SensorSample> latest = ring.peek_latest();
    expect(latest.has_value() && latest->sequence == 5, "latest is the last pushed");
    expect(ring.size() == 5, "peek does not remove");

    std::array<appfw::SensorSample, 2> out{};
    expect(ring.drain(out) == 2, "a span of 2 drains 2");
    expect(out[0].sequence == 1 && out[1].sequence == 2, "the two oldest, in order");
    expect(ring.size() == 3, "three remain");

    std::array<appfw::SensorSample, 8> rest{};
    expect(ring.drain(rest) == 3, "the remainder drains");
    expect(rest[0].sequence == 3 && rest[1].sequence == 4 && rest[2].sequence == 5,
           "the rest in arrival order");
    expect(ring.empty(), "empty after the drain");
    expect(ring.pushed() == 5, "pushed counts every push");
    expect(ring.dropped() == 0, "nothing was full, nothing dropped");
}

void case_overflow_drops_oldest_and_counts() {
    note_case("overflow overwrites the oldest, counts it, and keeps the newest");
    appfw::SensorSampleRing ring(3);
    for (std::uint64_t sequence = 1; sequence <= 7; ++sequence) {
        ring.push(vec_sample(SensorKind::Accelerometer, sequence));
    }
    expect(ring.size() == 3, "the ring holds its capacity");
    expect(ring.pushed() == 7, "seven pushed");
    expect(ring.dropped() == 4, "four overwritten (1-4), counted");
    expect(ring.pushed() == ring.size() + ring.dropped(), "pushed = held + dropped when drained "
                                                          "of nothing else");

    const std::optional<appfw::SensorSample> oldest = ring.peek_oldest();
    expect(oldest.has_value() && oldest->sequence == 5, "the horizon is sample 5");
    const std::optional<appfw::SensorSample> latest = ring.peek_latest();
    expect(latest.has_value() && latest->sequence == 7, "the newest survived");

    std::array<appfw::SensorSample, 3> out{};
    expect(ring.drain(out) == 3, "the retained three");
    expect(out[0].sequence == 5 && out[1].sequence == 6 && out[2].sequence == 7,
           "retained in order, gap at the front");
    // The gap between the last drained sequence before overflow (none here) and the first now
    // retained is the dropped count: a consumer can see loss without a side channel.
    expect(out[0].sequence - 1 == ring.dropped(), "the sequence gap equals the drop count");
}

void case_wrap_reuses_slots_in_order() {
    note_case("wrap: many cycles keep arrival order and exact accounting");
    appfw::SensorSampleRing ring(4);
    std::uint64_t expected_sequence = 1;
    // Interleave pushes and drains so head/tail cross the capacity boundary many times.
    for (int cycle = 0; cycle < 25; ++cycle) {
        for (int push_index = 0; push_index < 3; ++push_index) {
            ring.push(vec_sample(SensorKind::Magnetometer, expected_sequence));
            ++expected_sequence;
        }
        std::array<appfw::SensorSample, 4> out{};
        const std::size_t drained = ring.drain(out);
        expect(drained == 3, "each cycle drains its three");
        for (std::size_t index = 0; index < drained; ++index) {
            expect(out[index].sequence == expected_sequence - 3 + index, "order survives the wrap");
        }
        expect(ring.empty(), "empty at the cycle boundary");
    }
    expect(ring.dropped() == 0, "never full, never dropped");
    expect(ring.pushed() == 75, "75 pushed across the cycles");
}

void case_clear_discards_without_dropping() {
    note_case("clear empties and does not count the discard as a drop");
    appfw::SensorSampleRing ring(4);
    for (std::uint64_t sequence = 1; sequence <= 4; ++sequence) {
        ring.push(vec_sample(SensorKind::Orientation, sequence));
    }
    ring.clear();
    expect(ring.empty(), "cleared");
    expect(ring.dropped() == 0, "a clear is a discard, not a drop");
    expect(ring.pushed() == 4, "pushed is unaffected");

    // Sequences are the producer's, so they continue where they left off after a clear.
    ring.push(vec_sample(SensorKind::Orientation, 9));
    const std::optional<appfw::SensorSample> latest = ring.peek_latest();
    expect(latest.has_value() && latest->sequence == 9, "the sequence continues after clear");
}

void case_geo_samples_round_trip() {
    note_case("a geolocation sample keeps its GeoPosition through the ring");
    appfw::SensorSampleRing ring(2);
    appfw::SensorSample fix = appfw::SensorSample::make_geo(12.5, sample_geo());
    fix.sequence = 41;
    ring.push(fix);

    const std::optional<appfw::SensorSample> peeked = ring.peek_latest();
    expect(peeked.has_value() && peeked->kind == SensorKind::Geolocation, "kind survives");
    expect(peeked.has_value() && peeked->geo == sample_geo(), "the fix survives intact");
    expect(peeked.has_value() && peeked->vec3 == std::array<float, 3>{},
           "vec3 stays zeroed for a geo sample");

    std::array<appfw::SensorSample, 1> out{};
    expect(ring.drain(out) == 1 && out[0] == fix, "the drained sample equals the pushed one");
}

void case_empty_span_drains_nothing() {
    note_case("an empty span copies nothing and leaves the backlog");
    appfw::SensorSampleRing ring(2);
    ring.push(vec_sample(SensorKind::Accelerometer, 1));
    expect(ring.drain(std::span<appfw::SensorSample>{}) == 0, "empty span, zero copied");
    expect(ring.size() == 1, "the sample is still queued");
}

} // namespace

void run_sensor_ring_cases() {
    case_empty_ring();
    case_capacity_zero_clamps_to_one();
    case_fifo_order_and_partial_drain();
    case_overflow_drops_oldest_and_counts();
    case_wrap_reuses_slots_in_order();
    case_clear_discards_without_dropping();
    case_geo_samples_round_trip();
    case_empty_span_drains_nothing();
}

} // namespace sensor_test
