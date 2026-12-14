// SPDX-License-Identifier: MIT
//
// The driver of the sensor contract suite (docs/specs/sensors-v1.md). The cases live in two TUs -
// the sample ring in `sensor_ring_tests.cpp` and the scripted fake back end in
// `sensor_fake_tests.cpp` - and this one runs both, so the suite is one executable and one exit
// code. The ring cases run first deliberately: the fake's delivery is only meaningful once the
// buffer it feeds is proven.

#include "sensor_test_support.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string_view>

namespace sensor_test {
// Defined in `sensor_ring_tests.cpp`, `sensor_fake_tests.cpp` and `sensor_hub_tests.cpp`.
void run_sensor_ring_cases();
void run_sensor_fake_cases();
void run_sensor_hub_cases();
} // namespace sensor_test

namespace {

void note(std::string_view name) {
    tessera::testing::err() << "== " << name << "\n";
}

} // namespace

int main() {
    note("ring: bounded FIFO, drop-oldest, counters");
    sensor_test::run_sensor_ring_cases();

    note("fake: capabilities, negotiation, scripted delivery, last known");
    sensor_test::run_sensor_fake_cases();

    note("hub: latest/stream modes, refcounting, lifecycle, permission gate, builtin manifest");
    sensor_test::run_sensor_hub_cases();

    if (sensor_test::failures != 0) {
        tessera::testing::err() << "sensor: " << sensor_test::failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "sensor: ok\n";
    return 0;
}
