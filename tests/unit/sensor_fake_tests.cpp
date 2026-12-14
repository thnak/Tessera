// SPDX-License-Identifier: MIT
//
// The `FakeSensorBackend` cases (docs/specs/sensors-v1.md sections 6, 9 and 10): capability
// scripting, rate negotiation, scripted delivery to a sink, `last_known`, and the recorded
// start/stop calls the power rules are proven with. Deterministic: a `ManualClock` stamps every
// sample and the test is the producer thread.

#include "sensor_test_support.hpp"

#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>

namespace sensor_test {
namespace {

using appfw::SensorErrorKind;
using appfw::SensorKind;

void case_default_capabilities_are_desktop() {
    note_case("default fake: every kind supported, event-driven (no cap)");
    tessera::runtime::ManualClock clock;
    appfw::FakeSensorBackend backend(clock);

    const appfw::SensorBackendCapabilities capabilities = backend.capabilities();
    for (std::size_t index = 0; index < appfw::kSensorCount; ++index) {
        const appfw::SensorCapability capability = capabilities.per_kind[index];
        expect(capability.supported, "every kind supported by default");
        expect(capability.max_rate_hz == 0.0, "no cap by default (event-driven)");
    }
    expect(backend.name() == "fake", "the fake names itself");
    expect(!backend.last_known(SensorKind::Geolocation).has_value(),
           "no last known before anything is pushed");
    expect(!backend.is_running(SensorKind::Accelerometer), "nothing running at construction");
}

void case_capability_negotiation_unsupported() {
    note_case("an unsupported kind refuses start with Unsupported, recorded");
    tessera::runtime::ManualClock clock;
    appfw::FakeSensorBackend backend(clock);
    backend.set_supported(SensorKind::Gyroscope, false);

    RecordingSink sink;
    const auto result = backend.start(SensorKind::Gyroscope, 50.0, sink);
    expect(!result.has_value(), "the start is refused");
    expect(!result.has_value() && result.error().kind == SensorErrorKind::Unsupported,
           "the refusal is Unsupported");
    expect(!backend.is_running(SensorKind::Gyroscope), "a refused start does not run");
    expect(backend.starts_for(SensorKind::Gyroscope) == 1,
           "the refused call is still recorded (the power proof counts calls)");

    // The capability table is the module's source for that answer.
    expect(!backend.capabilities().supports(SensorKind::Gyroscope), "table says unsupported");
    expect(backend.capabilities().supports(SensorKind::Accelerometer), "the others still do");
}

void case_rate_clamps_to_max() {
    note_case("asking above the cap grants the cap; asking below grants the ask");
    tessera::runtime::ManualClock clock;
    appfw::FakeSensorBackend backend(clock);
    backend.set_max_rate(SensorKind::Accelerometer, 100.0);

    RecordingSink sink;
    const auto clamped = backend.start(SensorKind::Accelerometer, 250.0, sink);
    expect(clamped.has_value(), "an over-cap request is granted, clamped");
    if (clamped.has_value()) {
        expect_near(*clamped, 100.0, 1e-9, "granted is the cap, not the ask");
    }
    expect_near(backend.granted_rate(SensorKind::Accelerometer), 100.0, 1e-9,
                "granted_rate reports the clamp");

    backend.stop(SensorKind::Accelerometer);
    RecordingSink sink2;
    const auto under = backend.start(SensorKind::Accelerometer, 25.0, sink2);
    expect(under.has_value(), "an under-cap request is granted");
    if (under.has_value()) {
        expect_near(*under, 25.0, 1e-9, "granted is the ask");
    }
}

void case_invalid_rates_refuse() {
    note_case("zero, negative, infinite and NaN rates are InvalidRate");
    tessera::runtime::ManualClock clock;
    appfw::FakeSensorBackend backend(clock);
    RecordingSink sink;

    const double bad_rates[] = {0.0, -1.0, std::numeric_limits<double>::infinity(),
                                std::numeric_limits<double>::quiet_NaN()};
    for (const double rate : bad_rates) {
        const auto result = backend.start(SensorKind::Accelerometer, rate, sink);
        expect(!result.has_value(), "a bad rate is refused");
        expect(!result.has_value() && result.error().kind == SensorErrorKind::InvalidRate,
               "the refusal is InvalidRate");
        expect(!backend.is_running(SensorKind::Accelerometer), "a refused rate does not run");
    }
    expect(backend.starts_for(SensorKind::Accelerometer) == 4, "every attempt recorded");
}

void case_scripted_failure_fires_first() {
    note_case("fail_next_start scripts each refusal kind, in order, then stops");
    tessera::runtime::ManualClock clock;
    appfw::FakeSensorBackend backend(clock);
    backend.set_supported(SensorKind::Geolocation, false); // would be Unsupported...
    backend.fail_next_start(appfw::SensorError{SensorErrorKind::PermissionDenied, "denied"});
    backend.fail_next_start(appfw::SensorError{SensorErrorKind::Unavailable, "off"}, 2);

    RecordingSink sink;
    const auto first = backend.start(SensorKind::Geolocation, 1.0, sink);
    expect(!first.has_value() && first.error().kind == SensorErrorKind::PermissionDenied,
           "the scripted failure wins over the capability table");

    backend.set_supported(SensorKind::Geolocation, true);
    const auto second = backend.start(SensorKind::Geolocation, 1.0, sink);
    expect(!second.has_value() && second.error().kind == SensorErrorKind::Unavailable,
           "the first of the pair");
    const auto third = backend.start(SensorKind::Geolocation, 1.0, sink);
    expect(!third.has_value() && third.error().kind == SensorErrorKind::Unavailable,
           "the second of the pair");
    const auto fourth = backend.start(SensorKind::Geolocation, 1.0, sink);
    expect(fourth.has_value(), "the script is exhausted, the start succeeds");
}

void case_scripted_delivery_and_stamping() {
    note_case("push_sample stamps from the clock, sequences per kind, delivers to the sink");
    tessera::runtime::ManualClock clock(10.0);
    appfw::FakeSensorBackend backend(clock);
    RecordingSink sink;
    expect(backend.start(SensorKind::Accelerometer, 50.0, sink).has_value(), "started");

    clock.advance(0.02);
    const appfw::SensorSample first = backend.push_sample(
        appfw::SensorSample::make_vec3(SensorKind::Accelerometer, 0.0, 1.0F, 2.0F, 3.0F));
    expect(first.sequence == 1, "the first stamped sequence is 1");
    expect_near(first.t_seconds, 10.02, 1e-9, "stamped from the manual clock");

    clock.advance(0.02);
    const appfw::SensorSample second =
        backend.push_sample(vec_sample(SensorKind::Accelerometer, 0));
    expect(second.sequence == 2, "sequences increase per kind");

    expect(sink.samples.size() == 2, "both delivered synchronously");
    expect(sink.samples[0] == first && sink.samples[1] == second, "delivered as stamped");
    expect(backend.pushed().size() == 2, "the push record matches");

    // A caller-stamped sample keeps its stamp, and the fake's numbering steps ahead of it.
    const appfw::SensorSample stamped =
        backend.push_sample(vec_sample(SensorKind::Accelerometer, 40, 9.0F));
    expect(stamped.sequence == 40, "a supplied sequence is honoured");
    const appfw::SensorSample next = backend.push_sample(vec_sample(SensorKind::Accelerometer, 0));
    expect(next.sequence == 41, "the fake's numbering resumed after the supplied one");

    // Another kind has its own sequence space.
    const appfw::SensorSample gyro = backend.push_sample(vec_sample(SensorKind::Gyroscope, 0));
    expect(gyro.sequence == 1, "sequences are per kind");
    expect(sink.samples.size() == 4, "the gyro push was not delivered (not running)");
    expect(backend.undelivered(SensorKind::Gyroscope) == 1, "counted as undelivered");
}

void case_push_before_start_is_counted_not_lost() {
    note_case("pushing while not running records last_known and counts undelivered");
    tessera::runtime::ManualClock clock(3.0);
    appfw::FakeSensorBackend backend(clock);

    const appfw::SensorSample pushed = backend.push_geo(sample_geo());
    expect(pushed.kind == SensorKind::Geolocation, "the geo push stamps the kind");
    expect(backend.undelivered(SensorKind::Geolocation) == 1, "undelivered counted");
    const std::optional<appfw::SensorSample> known = backend.last_known(SensorKind::Geolocation);
    expect(known.has_value() && known->geo == sample_geo(), "the fix is still the last known");

    RecordingSink sink;
    expect(backend.start(SensorKind::Geolocation, 1.0, sink).has_value(), "started after");
    expect(sink.samples.empty(), "the pre-start fix is not replayed into the sink");
    expect(backend.last_known(SensorKind::Geolocation).has_value(),
           "last_known survives the start");
}

void case_last_known_preset_and_retention() {
    note_case("set_last_known presets; stop retains; clear removes");
    tessera::runtime::ManualClock clock(7.0);
    appfw::FakeSensorBackend backend(clock);

    backend.set_last_known(SensorKind::Geolocation,
                           appfw::SensorSample::make_geo(0.0, sample_geo()));
    const std::optional<appfw::SensorSample> preset = backend.last_known(SensorKind::Geolocation);
    expect(preset.has_value(), "preset present");
    if (preset.has_value()) {
        expect_near(preset->t_seconds, 7.0, 1e-9, "an unstamped preset takes the clock");
        expect(preset->sequence == 1, "an unsequenced preset takes the next sequence");
        expect(preset->geo.latitude_deg == sample_geo().latitude_deg, "the fix is the preset");
    }

    RecordingSink sink;
    expect(backend.start(SensorKind::Geolocation, 1.0, sink).has_value(), "started");
    const appfw::SensorSample live = backend.push_geo(sample_geo());
    expect(backend.last_known(SensorKind::Geolocation).has_value() &&
               backend.last_known(SensorKind::Geolocation)->sequence == live.sequence,
           "a live push replaces the preset");

    backend.stop(SensorKind::Geolocation);
    const std::optional<appfw::SensorSample> after_stop =
        backend.last_known(SensorKind::Geolocation);
    expect(after_stop.has_value() && after_stop->sequence == live.sequence,
           "last_known is retained across stop (the paused-fix rule)");

    backend.clear_last_known(SensorKind::Geolocation);
    expect(!backend.last_known(SensorKind::Geolocation).has_value(), "cleared");
}

void case_start_stop_bookkeeping() {
    note_case("start/stop are recorded, idempotent and sink-checked");
    tessera::runtime::ManualClock clock;
    appfw::FakeSensorBackend backend(clock);
    RecordingSink sink;
    RecordingSink other_sink;

    expect(backend.start(SensorKind::Orientation, 10.0, sink).has_value(), "first start");
    const auto again = backend.start(SensorKind::Orientation, 10.0, sink);
    expect(again.has_value(), "re-start with the same sink is idempotent");
    if (again.has_value()) {
        expect_near(*again, 10.0, 1e-9, "the granted rate is unchanged");
    }
    const auto busy = backend.start(SensorKind::Orientation, 10.0, other_sink);
    expect(!busy.has_value() && busy.error().kind == SensorErrorKind::Busy,
           "a different sink while running is Busy");

    backend.stop(SensorKind::Orientation);
    expect(!backend.is_running(SensorKind::Orientation), "stopped");
    backend.stop(SensorKind::Orientation); // must be a harmless no-op

    // Delivery follows the running state, not the history.
    backend.push_sample(vec_sample(SensorKind::Orientation, 0));
    expect(sink.samples.empty(), "nothing delivered after stop");
    expect(backend.undelivered(SensorKind::Orientation) == 1, "counted");

    expect(backend.starts_for(SensorKind::Orientation) == 3, "three start calls recorded");
    expect(backend.stops_for(SensorKind::Orientation) == 2, "two stop calls recorded");
    const std::vector<appfw::FakeSensorCall>& calls = backend.calls();
    expect(calls.size() == 5, "the call log is complete");
    expect(calls[0].is_start && calls[3].kind == SensorKind::Orientation && !calls[3].is_start,
           "calls are in order with their kinds");
}

void case_fail_running_reaches_on_error() {
    note_case("fail_running delivers on_error only while running");
    tessera::runtime::ManualClock clock;
    appfw::FakeSensorBackend backend(clock);
    RecordingSink sink;

    backend.fail_running(SensorKind::Magnetometer,
                         appfw::SensorError{SensorErrorKind::Unavailable, "gone"});
    expect(backend.error_reports() == 0, "no sink, no report");
    expect(sink.errors.empty(), "nothing reached the sink");

    expect(backend.start(SensorKind::Magnetometer, 20.0, sink).has_value(), "started");
    backend.fail_running(SensorKind::Magnetometer,
                         appfw::SensorError{SensorErrorKind::Unavailable, "gone"});
    expect(backend.error_reports() == 1, "reported");
    expect(sink.errors.size() == 1 && sink.errors[0].kind == SensorErrorKind::Unavailable,
           "the sink heard it");
    expect(sink.error_kinds.size() == 1 && sink.error_kinds[0] == SensorKind::Magnetometer,
           "with its kind");
    expect(sink.errors[0].detail == "gone", "with its detail token");
}

void case_sink_into_ring_round_trip() {
    note_case("the hub shape: sink copies into the ring, the frame drains it");
    tessera::runtime::ManualClock clock;
    appfw::FakeSensorBackend backend(clock);
    RingSink sink(2); // capacity 2: the third push must drop the first, counted

    expect(backend.start(SensorKind::Accelerometer, 100.0, sink).has_value(), "started");
    for (int index = 0; index < 3; ++index) {
        clock.advance(0.01);
        backend.push_sample(vec_sample(SensorKind::Accelerometer, 0));
    }
    expect(sink.ring.size() == 2, "the ring held two");
    expect(sink.ring.dropped() == 1, "the oldest was dropped and counted");

    std::array<appfw::SensorSample, 2> frame{};
    expect(sink.ring.drain(frame) == 2, "the frame drains what survived");
    expect(frame[0].sequence == 2 && frame[1].sequence == 3, "sequences 2 and 3, gap visible");
    // A full drain empties the ring, so latest-value mode sees nothing until the next sample -
    // which is the honest answer, and the next push is what refills it.
    expect(!sink.ring.peek_latest().has_value(), "drained empty: no latest until the next push");
    backend.push_sample(vec_sample(SensorKind::Accelerometer, 0));
    expect(sink.ring.peek_latest().has_value() && sink.ring.peek_latest()->sequence == 4,
           "latest-value mode sees the newest after the next push");
}

void case_names_round_trip() {
    note_case("names: every kind and error kind round-trips, unknown is explicit");
    const SensorKind kinds[] = {SensorKind::Accelerometer, SensorKind::Gyroscope,
                                SensorKind::Magnetometer, SensorKind::Orientation,
                                SensorKind::Geolocation};
    for (const SensorKind kind : kinds) {
        SensorKind out = SensorKind::Accelerometer;
        expect(appfw::sensor_from_name(appfw::sensor_name(kind), out), "name parses back");
        expect(out == kind, "and to the same kind");
        expect(appfw::sensor_is_geolocation(kind) == (kind == SensorKind::Geolocation),
               "only geolocation is geo");
    }
    SensorKind out = SensorKind::Accelerometer;
    expect(!appfw::sensor_from_name("pressure", out), "an unknown name is refused");
    expect(!appfw::sensor_from_name("", out), "an empty name is refused");

    expect(appfw::sensor_error_kind_name(SensorErrorKind::Unsupported) == "unsupported",
           "stable error tokens");
    expect(appfw::sensor_error_kind_name(SensorErrorKind::PermissionDenied) == "permission-denied",
           "stable error tokens");
    expect(appfw::all_sensors_mask() != 0, "the mask covers the set");
    expect((appfw::all_sensors_mask() & appfw::sensor_mask(SensorKind::Geolocation)) != 0,
           "the mask includes geolocation");
}

} // namespace

void run_sensor_fake_cases() {
    case_default_capabilities_are_desktop();
    case_capability_negotiation_unsupported();
    case_rate_clamps_to_max();
    case_invalid_rates_refuse();
    case_scripted_failure_fires_first();
    case_scripted_delivery_and_stamping();
    case_push_before_start_is_counted_not_lost();
    case_last_known_preset_and_retention();
    case_start_stop_bookkeeping();
    case_fail_running_reaches_on_error();
    case_sink_into_ring_round_trip();
    case_names_round_trip();
}

} // namespace sensor_test
