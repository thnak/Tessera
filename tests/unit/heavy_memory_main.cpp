// SPDX-License-Identifier: MIT
//
// The driver of the heavy-memory suite (docs/specs/heavy-memory-v1.md sections 4, 5, 7, 9).
// The cases live in three TUs - budget accounting, the pressure registry, and the capture
// pressure host - plus the steady-state allocation proof in its own TU (it replaces global
// operator new). One binary, one exit code.

#include "heavy_memory_test_support.hpp"
#include "tessera/testing/err_stream.hpp"

namespace heavy_memory_test {
// Defined in `heavy_budget_tests.cpp`, `pressure_registry_tests.cpp`,
// `capture_pressure_host_tests.cpp` and `heavy_memory_allocation.cpp` (which replaces global
// operator new, so it owns its own TU - the capture suite's reason).
void run_heavy_budget_cases();
void run_pressure_registry_cases();
void run_capture_pressure_host_cases();
void run_pressure_detector_cases();
void run_progress_watchdog_cases();
void run_progress_watchdog_stuck_cases();
void run_memory_admission_cases();
void run_pressure_priority_cases();
void run_pressure_recovery_cases();
void run_gpu_pressure_cases();
void run_service_unload_cases();
void run_heavy_retention_cases();
void run_heavy_leak_cases();
void run_heavy_teardown_cases();
void run_heavy_memory_allocation_cases();
} // namespace heavy_memory_test

namespace {

void note(std::string_view name) {
    tessera::testing::err() << "== " << name << "\n";
}

} // namespace

int main() {
    note("budget: reserve/release/refuse, counters, peak, zero semantics, concurrency");
    heavy_memory_test::run_heavy_budget_cases();

    note("pressure: ordering, levels, RAII, capacity, fake-pool lease contract");
    heavy_memory_test::run_pressure_registry_cases();

    note("capture host: ladder trim/shrink/degrade, in-flight untouched");
    heavy_memory_test::run_capture_pressure_host_cases();

    note("detector: escalation table, cooldown, queue marshalling, de-escalation, diagnostic");
    heavy_memory_test::run_pressure_detector_cases();

    note("watchdog: stall ladder, idle honesty, quarantine accounting, polling");
    heavy_memory_test::run_progress_watchdog_cases();
    heavy_memory_test::run_progress_watchdog_stuck_cases();

    note("admission: three-class declaration, walls, RAII, live accounting, diagnostic");
    heavy_memory_test::run_memory_admission_cases();

    note("priority: level x priority matrix, P0/P4 gating, stop-at-sufficient, hysteresis");
    heavy_memory_test::run_pressure_priority_cases();

    note("recovery: resume after de-escalation, re-admission, reverse order, backoff, watchdog");
    heavy_memory_test::run_pressure_recovery_cases();

    note("gpu pressure: RHI alloc-failure seam, declared GPU budget threshold, driver "
         "corroboration");
    heavy_memory_test::run_gpu_pressure_cases();

    note(
        "bridge: PressureRegistry Unload drives ServiceRunner::stop_service (P4, no auto-restart)");
    heavy_memory_test::run_service_unload_cases();

    note("retention: tracker/pool movement events name the retaining handle/lease");
    heavy_memory_test::run_heavy_retention_cases();

    note("leak: service-scope snapshot/compare over pool/sinks/watchdog/budget");
    heavy_memory_test::run_heavy_leak_cases();

    note("teardown: reserve -> relieve (asked in-flight) -> stop drains last");
    heavy_memory_test::run_heavy_teardown_cases();

    note("allocation: tracker/registry/step allocate nothing in steady state");
    heavy_memory_test::run_heavy_memory_allocation_cases();

    if (heavy_memory_test::failures != 0) {
        tessera::testing::err() << "heavy_memory: " << heavy_memory_test::failures
                                << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "heavy_memory: ok\n";
    return 0;
}
