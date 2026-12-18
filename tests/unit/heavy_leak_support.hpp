// SPDX-License-Identifier: MIT
//
// Service-scope leak assertion (docs/design/appfw-vs-gpui.md section 9 item 2, the GPUI
// `assert_no_new_leaks()` analogue for heavy services).
//
// The shape is snapshot/compare around a service lifetime: capture the counters before the
// service starts, run it, close its `TaskScope` and run the reverse stop, then assert nothing
// the service registered survives - no pool lease, no pressure-sink registration, no watchdog
// registration, no budget reservation. `HeavySnapshot` carries only the counters the owning
// seams already expose (`FramePool::outstanding`, `PressureRegistry::sink_count`,
// `ProgressWatchdog::registration_count`, `HeavyBudgetTracker::snapshot` live fields), so the
// helper invents no accounting of its own: it compares the seams, never copies a counter.
//
// `expect_no_new_leaks(baseline, now, label)` is the post-stop assertion: every counter must be
// back at its baseline. Returning the live figures to baseline is the whole contract ("a leak
// is a counter that refuses to reach zero", heavy-memory-v1 section 9); the label names the
// service in the failure line so a leak report says *which* scope leaked, never payload.
//
// Threading honesty: snapshots read atomics the producer threads already publish, so the
// helper is safe to call from the owning (UI/test) thread after the service's threads have
// joined or been drained - the same checkpoint rule `snapshot()` states. It must not be called
// while a producer is still mid-step: a live figure there is in-flight work, not a leak, which
// is exactly what the teardown-order test (slice 3) pins separately.

#pragma once

#include "tessera/appfw/capture_pool.hpp"
#include "tessera/appfw/heavy_budget.hpp"
#include "tessera/appfw/pressure_registry.hpp"
#include "tessera/appfw/progress_watchdog.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace heavy_leak_test {

namespace appfw = tessera::appfw;

// One checkpoint of every leak-relevant counter a heavy service can leave behind. `label`
// names the scope for failure reports (borrowed; typically a literal).
struct HeavySnapshot {
    std::string_view label;
    std::size_t pool_leases = 0;
    std::size_t pressure_sinks = 0;
    std::size_t watchdog_registrations = 0;
    std::uint64_t budget_live[appfw::kHeavyBudgetFieldCount] = {};
    std::uint64_t budget_rejected = 0;

    [[nodiscard]] std::uint64_t live_bytes(appfw::HeavyBudgetField field) const noexcept {
        return budget_live[static_cast<std::size_t>(field)];
    }
};

inline int failures = 0;

inline bool expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: heavy_leak: " << message << "\n";
        ++failures;
    }
    return condition;
}

// Reads the four seams at one checkpoint. Each seam is borrowed; any may be null when the
// scope under test does not use it (the snapshot then records 0 for that seam and the compare
// still pins "nothing appeared").
[[nodiscard]] inline HeavySnapshot capture_snapshot(std::string_view label,
                                                    const appfw::FramePool* pool,
                                                    const appfw::PressureRegistry* pressure,
                                                    const appfw::ProgressWatchdog* watchdog,
                                                    const appfw::HeavyBudgetTracker* tracker) {
    HeavySnapshot snapshot;
    snapshot.label = label;
    if (pool != nullptr) {
        snapshot.pool_leases = pool->outstanding();
    }
    if (pressure != nullptr) {
        snapshot.pressure_sinks = pressure->sink_count();
    }
    if (watchdog != nullptr) {
        snapshot.watchdog_registrations = watchdog->registration_count();
    }
    if (tracker != nullptr) {
        const appfw::HeavyCounters counters = tracker->snapshot();
        for (std::size_t index = 0; index < appfw::kHeavyBudgetFieldCount; ++index) {
            snapshot.budget_live[index] = counters.live[index];
        }
        snapshot.budget_rejected = counters.allocations_rejected;
    }
    return snapshot;
}

// The post-stop assertion: `now` must be back at `baseline` on every seam the scope used.
// Peak/rejected figures are deliberately not compared - they are cumulative diagnostics, not
// outstanding state. Returns false (and reports each drifted seam by name/size) on any leak.
// `expected_probe` marks a deliberate negative test (the suite checks the helper can fail): its
// drift is printed as an informational probe note rather than a FAIL line, and does not count as
// a suite failure, so a green sanitizer log stops looking like a live leak report (issue #1891).
inline bool expect_no_new_leaks(const HeavySnapshot& baseline, const HeavySnapshot& now,
                                std::string_view scope_label, bool expected_probe = false) {
    bool clean = true;
    const auto check = [&clean, scope_label, expected_probe](bool ok, std::string_view seam,
                                                             std::uint64_t expected,
                                                             std::uint64_t actual) {
        if (!ok) {
            if (expected_probe) {
                tessera::testing::err()
                    << "note: heavy_leak probe (expected drift): " << scope_label << " " << seam
                    << " (expected " << expected << ", actual " << actual << ")\n";
            } else {
                tessera::testing::err()
                    << "FAIL: heavy_leak: " << scope_label << " leaked " << seam << " (expected "
                    << expected << ", actual " << actual << ")\n";
            }
            clean = false;
        }
    };
    check(now.pool_leases == baseline.pool_leases, "pool lease(s)", baseline.pool_leases,
          now.pool_leases);
    check(now.pressure_sinks == baseline.pressure_sinks, "pressure sink(s)",
          baseline.pressure_sinks, now.pressure_sinks);
    check(now.watchdog_registrations == baseline.watchdog_registrations, "watchdog registration(s)",
          baseline.watchdog_registrations, now.watchdog_registrations);
    for (std::size_t index = 0; index < appfw::kHeavyBudgetFieldCount; ++index) {
        const auto field = static_cast<appfw::HeavyBudgetField>(index);
        if (now.budget_live[index] != baseline.budget_live[index]) {
            if (expected_probe) {
                tessera::testing::err()
                    << "note: heavy_leak probe (expected drift): " << scope_label << " budget "
                    << appfw::heavy_budget_field_name(field) << " (expected "
                    << baseline.budget_live[index] << ", actual " << now.budget_live[index]
                    << ")\n";
            } else {
                tessera::testing::err() << "FAIL: heavy_leak: " << scope_label << " leaked budget "
                                        << appfw::heavy_budget_field_name(field) << " (expected "
                                        << baseline.budget_live[index] << ", actual "
                                        << now.budget_live[index] << ")\n";
            }
            clean = false;
        }
    }
    if (!clean && !expected_probe) {
        ++failures;
    }
    return clean;
}

} // namespace heavy_leak_test
