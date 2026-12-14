// SPDX-License-Identifier: MIT
//
// S1 compute primitives driver (compute-dataflow section 11.1 S1 row, ADR-102 decision 2).
// Four suites, one binary, one exit code:
//
//   * `spsc_ring_tests.cpp`             - wrap, all three drop policies, counters, stress
//   * `latest_mailbox_tests.cpp`        - newest-wins, generation, concurrent bounded loop
//   * `service_thread_tests.cpp`        - start/stop/join deadline, faults, abandon, scope use
//   * `observable_publisher_tests.cpp`  - coalescing, min-interval gating, UI-thread-only set

#include "compute_primitives_test_support.hpp"
#include "tessera/testing/err_stream.hpp"

namespace compute_test {
int run_spsc_ring_tests();
int run_latest_mailbox_tests();
int run_service_thread_tests();
int run_observable_publisher_tests();
} // namespace compute_test

int main() {
    const int ring_failures = compute_test::run_spsc_ring_tests();
    const int mailbox_failures = compute_test::run_latest_mailbox_tests();
    const int service_failures = compute_test::run_service_thread_tests();
    const int publisher_failures = compute_test::run_observable_publisher_tests();
    const int failures = ring_failures + mailbox_failures + service_failures + publisher_failures;
    if (failures != 0 || compute_test::failures != 0) {
        tessera::testing::err() << "appfw_compute_primitives: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "appfw_compute_primitives: ok\n";
    return 0;
}
