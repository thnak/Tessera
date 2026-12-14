// SPDX-License-Identifier: MIT
//
// `HeavyBudgetTracker` contract (docs/specs/heavy-memory-v1.md sections 4, 5; section 9
// "budget refusal" and "lease accounting").
//
// What this asserts, and why each one matters:
//
// * Reserve/release exactness: live moves by exactly the reserved amount, peak is the
//   high-water mark, release returns to zero - the counter arithmetic the leak assertion reads.
// * Refusal as a value: an over-budget reserve returns `BudgetExceeded` with field/requested/
//   live/limit, moves nothing except `allocations_rejected`, and is mirrored in `last_refusal()`.
//   Never silent growth (section 4.3).
// * Zero semantics: a 0 field is unbudgeted (reserve always succeeds, still counted); an
//   all-zero budget is `UndeclaredBudget` from `validate`; a zero-byte reserve and an
//   over-release are `InvalidAmount` and move nothing.
// * Concurrency: N threads reserve/release in bounded loops synchronized by atomic start gate +
//   latch joins only (no sleeps): final live is exactly zero and peak is the sum bound - no
//   lost update, no double-charge.

#include "heavy_memory_test_support.hpp"
#include "tessera/appfw/heavy_budget.hpp"

#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

namespace heavy_memory_test {

namespace appfw = tessera::appfw;

namespace {

using appfw::HeavyBudget;
using appfw::HeavyBudgetErrorKind;
using appfw::HeavyBudgetField;
using appfw::HeavyBudgetTracker;

void reserve_release_exactness_and_peak() {
    note_case("budget: reserve/release exact, peak high-water, snapshot fields");
    HeavyBudget budget;
    budget.cpu_arena_bytes = 1000;
    budget.max_leases = 4;
    HeavyBudgetTracker tracker(budget);

    expect(tracker.reserve(HeavyBudgetField::CpuArenaBytes, 400).has_value(), "first reserve ok");
    expect(tracker.live(HeavyBudgetField::CpuArenaBytes) == 400, "live after first reserve");
    expect(tracker.reserve(HeavyBudgetField::CpuArenaBytes, 300).has_value(), "second reserve ok");
    expect(tracker.live(HeavyBudgetField::CpuArenaBytes) == 700, "live accumulates");
    expect(tracker.peak(HeavyBudgetField::CpuArenaBytes) == 700, "peak is the high-water mark");

    expect(tracker.release(HeavyBudgetField::CpuArenaBytes, 200).has_value(), "release ok");
    expect(tracker.live(HeavyBudgetField::CpuArenaBytes) == 500, "live after release");
    expect(tracker.peak(HeavyBudgetField::CpuArenaBytes) == 700, "peak does not fall with release");

    expect(tracker.reserve(HeavyBudgetField::Leases, 2).has_value(), "lease reserve ok");
    const auto counters = tracker.snapshot();
    expect(counters.live_bytes(HeavyBudgetField::CpuArenaBytes) == 500, "snapshot live arena");
    expect(counters.peak_bytes == 700, "snapshot peak_bytes spans byte fields");
    expect(counters.outstanding_leases == 2, "snapshot outstanding_leases");
    expect(counters.allocations_rejected == 0, "no refusals yet");

    expect(tracker.release(HeavyBudgetField::CpuArenaBytes, 500).has_value(), "drain arena");
    expect(tracker.release(HeavyBudgetField::Leases, 2).has_value(), "drain leases");
    expect(tracker.live(HeavyBudgetField::CpuArenaBytes) == 0, "arena back to zero");
    expect(tracker.snapshot().outstanding_leases == 0, "leases back to zero at clean stop");
}

void refusal_is_a_value_with_counter() {
    note_case("budget: over-budget reserve refuses as value, counter + last_refusal");
    HeavyBudget budget;
    budget.cpu_arena_bytes = 100;
    HeavyBudgetTracker tracker(budget);
    expect(tracker.reserve(HeavyBudgetField::CpuArenaBytes, 80).has_value(), "seed reserve");

    const auto refused = tracker.reserve(HeavyBudgetField::CpuArenaBytes, 30);
    expect(!refused.has_value(), "over-budget reserve refuses");
    if (!refused.has_value()) {
        const auto& error = refused.error();
        expect(error.kind == HeavyBudgetErrorKind::BudgetExceeded, "refusal kind");
        expect(error.field == HeavyBudgetField::CpuArenaBytes, "refusal field");
        expect(error.requested == 30, "refusal requested");
        expect(error.live == 80, "refusal live");
        expect(error.limit == 100, "refusal limit");
    }
    expect(tracker.live(HeavyBudgetField::CpuArenaBytes) == 80, "refusal moves nothing");
    expect(tracker.snapshot().allocations_rejected == 1, "refusal counted once");
    const auto last = tracker.last_refusal();
    expect(last.kind == HeavyBudgetErrorKind::BudgetExceeded && last.requested == 30,
           "last_refusal mirrors the refusal");
    expect(appfw::heavy_budget_error_kind_name(last.kind) == "budget_exceeded", "kind name");

    // Overflow must refuse, not wrap under the cap.
    const auto wrapped = tracker.reserve(HeavyBudgetField::CpuArenaBytes, UINT64_MAX);
    expect(!wrapped.has_value(), "huge reserve refuses instead of wrapping");
    expect(tracker.snapshot().allocations_rejected == 2, "second refusal counted");
}

void zero_semantics() {
    note_case("budget: zero field unbudgeted-but-counted; all-zero invalid; zero-amount invalid");
    HeavyBudget budget;
    budget.cpu_arena_bytes = 100; // gpu_bytes left 0 = not budgeted
    HeavyBudgetTracker tracker(budget);
    expect(!tracker.budgeted(HeavyBudgetField::GpuBytes), "zero field is unbudgeted");
    expect(tracker.budgeted(HeavyBudgetField::CpuArenaBytes), "set field is budgeted");
    expect(tracker.reserve(HeavyBudgetField::GpuBytes, 1'000'000).has_value(),
           "unbudgeted field never refuses");
    expect(tracker.live(HeavyBudgetField::GpuBytes) == 1'000'000,
           "unbudgeted field is still counted");

    expect(!appfw::validate(HeavyBudget{}).has_value(), "all-zero budget refused by validate");
    expect(appfw::validate(budget).has_value(), "one-field budget validates");
    expect(HeavyBudget{}.unbounded(), "empty budget reports unbounded");

    const auto zero_amount = tracker.reserve(HeavyBudgetField::CpuArenaBytes, 0);
    expect(!zero_amount.has_value() &&
               zero_amount.error().kind == HeavyBudgetErrorKind::InvalidAmount,
           "zero-byte reserve is invalid_amount");
    expect(tracker.snapshot().allocations_rejected == 0, "invalid amount is not a budget refusal");

    const auto over_release = tracker.release(HeavyBudgetField::CpuArenaBytes, 5);
    expect(!over_release.has_value() &&
               over_release.error().kind == HeavyBudgetErrorKind::InvalidAmount,
           "over-release is invalid_amount");
    expect(tracker.live(HeavyBudgetField::CpuArenaBytes) == 0, "over-release moves nothing");
}

void set_budget_below_live_refused() {
    note_case("budget: set_budget below live refused; cap at live installs");
    HeavyBudget budget;
    budget.cpu_arena_bytes = 1000;
    HeavyBudgetTracker tracker(budget);
    expect(tracker.reserve(HeavyBudgetField::CpuArenaBytes, 600).has_value(), "seed");

    HeavyBudget too_low = budget;
    too_low.cpu_arena_bytes = 500;
    const auto refused = tracker.set_budget(too_low);
    expect(!refused.has_value() && refused.error().kind == HeavyBudgetErrorKind::InvalidAmount,
           "cap below live refused");
    expect(tracker.budget().cpu_arena_bytes == 1000, "refused set_budget installs nothing");

    HeavyBudget lowered = budget;
    lowered.cpu_arena_bytes = 600;
    expect(tracker.set_budget(lowered).has_value(), "cap at live installs");
    expect(tracker.budget().cpu_arena_bytes == 600, "cap now in force");
}

void zero_amount_peak_stays_zero() {
    note_case("budget: zero-amount reserve leaves peak at zero (no phantom high-water)");
    HeavyBudgetTracker tracker(HeavyBudget{1000, 0, 0, 0, 0});
    const auto refused = tracker.reserve(HeavyBudgetField::CpuArenaBytes, 0);
    expect(!refused.has_value() && refused.error().kind == HeavyBudgetErrorKind::InvalidAmount,
           "zero reserve refused");
    expect(tracker.peak(HeavyBudgetField::CpuArenaBytes) == 0, "peak untouched by zero reserve");
    expect(tracker.snapshot().peak_bytes == 0, "peak_bytes untouched");
}

void copies_and_upload_counters() {
    note_case("budget: copies/upload notes accumulate as plain counters");
    HeavyBudgetTracker tracker(HeavyBudget{1000, 0, 0, 0, 0});
    tracker.note_copies(3);
    tracker.note_copies(1);
    tracker.note_upload_bytes(4096);
    const auto counters = tracker.snapshot();
    expect(counters.copies_per_frame == 4, "copies accumulate");
    expect(counters.upload_bytes == 4096, "upload bytes accumulate");
}

void concurrent_reserve_release_bounded() {
    note_case("budget: concurrent reserve/release ends exactly at zero (atomics only)");
    constexpr std::uint64_t kThreads = 4;
    constexpr std::uint64_t kIterations = 2000;
    constexpr std::uint64_t kAmount = 7;
    HeavyBudget budget;
    budget.cpu_arena_bytes = kThreads * kIterations * kAmount; // exactly the max live
    budget.max_leases = kThreads * kIterations;
    HeavyBudgetTracker tracker(budget);

    std::atomic<bool> go{false};
    std::atomic<std::uint64_t> refusals{0};
    std::vector<std::thread> workers;
    workers.reserve(kThreads);
    for (std::uint64_t thread_index = 0; thread_index < kThreads; ++thread_index) {
        workers.emplace_back([&] {
            while (!go.load(std::memory_order_acquire)) {
            }
            for (std::uint64_t iteration = 0; iteration < kIterations; ++iteration) {
                if (!tracker.reserve(HeavyBudgetField::CpuArenaBytes, kAmount).has_value() ||
                    !tracker.reserve(HeavyBudgetField::Leases, 1).has_value()) {
                    refusals.fetch_add(1, std::memory_order_relaxed);
                    continue;
                }
                const auto result_1 = tracker.release(HeavyBudgetField::CpuArenaBytes, kAmount);
                expect(result_1.has_value(), "budget operation succeeds");
                const auto result_2 = tracker.release(HeavyBudgetField::Leases, 1);
                expect(result_2.has_value(), "budget operation succeeds");
            }
        });
    }
    go.store(true, std::memory_order_release);
    for (auto& worker : workers) {
        worker.join();
    }
    expect(refusals.load(std::memory_order_relaxed) == 0, "no refusal under the exact bound");
    const auto counters = tracker.snapshot();
    expect(counters.live_bytes(HeavyBudgetField::CpuArenaBytes) == 0,
           "concurrent live returns to zero");
    expect(counters.outstanding_leases == 0, "concurrent leases return to zero");
    expect(counters.peak_bytes <= kThreads * kAmount,
           "peak within one round of all threads' charges");
    expect(counters.peak_for(HeavyBudgetField::Leases) <= kThreads, "lease peak bounded");
}

} // namespace

void run_heavy_budget_cases() {
    reserve_release_exactness_and_peak();
    refusal_is_a_value_with_counter();
    zero_semantics();
    set_budget_below_live_refused();
    zero_amount_peak_stays_zero();
    copies_and_upload_counters();
    concurrent_reserve_release_bounded();
}

} // namespace heavy_memory_test
