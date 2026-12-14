// SPDX-License-Identifier: MIT
//
// The shared harness of the sensor contract suite (docs/specs/sensors-v1.md). Header-only: the
// suite is split across `sensor_ring_tests.cpp` (the ring) and `sensor_fake_tests.cpp` (the fake
// back end) because each TU has to stay inside the file-size budget, and the fixture is identical.

#pragma once

#include "tessera/appfw/sensor.hpp"
#include "tessera/appfw/sensor_fake.hpp"
#include "tessera/appfw/sensor_ring.hpp"
#include "tessera/testing/err_stream.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace sensor_test {

namespace appfw = tessera::appfw;

// The failure count of the test binary. Inline, so the TUs share one counter and one exit code.
inline int failures = 0;

inline bool expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
    return condition;
}

inline void expect_near(double actual, double wanted, double epsilon, std::string_view message) {
    double difference = actual - wanted;
    if (difference < 0.0) {
        difference = -difference;
    }
    if (!(difference <= epsilon)) {
        tessera::testing::err() << "FAIL: " << message << " (actual " << actual << ", wanted "
                                << wanted << ")\n";
        ++failures;
    }
}

inline void note_case(std::string_view name) {
    tessera::testing::err() << "case: " << name << "\n";
}

// A sink that records. It never touches the sample after `on_sample` returns, which is the
// seam's whole point: the fake hands a const ref valid only for the call.
struct RecordingSink final : appfw::SensorSink {
    void on_sample(const appfw::SensorSample& sample) override {
        samples.push_back(sample);
    }
    void on_error(appfw::SensorKind kind, const appfw::SensorError& error) override {
        errors.push_back(error);
        error_kinds.push_back(kind);
    }

    std::vector<appfw::SensorSample> samples;
    std::vector<appfw::SensorError> errors;
    std::vector<appfw::SensorKind> error_kinds;
};

// A sink that copies into a ring on the delivering thread, exactly as the hub's sink will: the
// stand-in for the next slice's completion-queue post.
struct RingSink final : appfw::SensorSink {
    explicit RingSink(std::size_t capacity)
        : ring(capacity) {}

    void on_sample(const appfw::SensorSample& sample) override {
        ring.push(sample);
    }

    appfw::SensorSampleRing ring;
};

inline appfw::SensorSample vec_sample(appfw::SensorKind kind, std::uint64_t sequence,
                                      float x = 1.0F, float y = 2.0F, float z = 3.0F) {
    appfw::SensorSample sample = appfw::SensorSample::make_vec3(kind, 0.0, x, y, z);
    sample.sequence = sequence;
    return sample;
}

inline appfw::GeoPosition sample_geo() {
    appfw::GeoPosition geo;
    geo.latitude_deg = 51.507364;
    geo.longitude_deg = -0.127733;
    geo.altitude_m = 11.0;
    geo.accuracy_m = 5.0;
    geo.heading_deg = 90.0;
    geo.speed_mps = 1.4;
    return geo;
}

} // namespace sensor_test
