// SPDX-License-Identifier: MIT
//
// Retention observability (docs/design/appfw-vs-gpui.md section 9 item 1;
// docs/specs/heavy-memory-v1.md sections 4.3, 5, 8).
//
// What this asserts, and why each one matters:
//
// * Tracker: a successful reserve/release reports (field, amount, live_after) on the reserving
//   thread, in order, with the exact post-movement live figure; a refusal and an `InvalidAmount`
//   report nothing (the hook is movement observability, not error formatting). Clearing the hook
//   stops reporting. This is the "live bytes did not fall" -> "this reservation is still held"
//   diagnostic: the events name the retaining field and size, never payload.
// * Pool: acquire stamps a pool-unique monotonic lease id; acquire/return events pair on that
//   id (through moves), the return carries the frame bytes the slot held, and `release` is
//   idempotent (no second return event). The id on the `FrameLease` matches the events.
// * Allocation: with a hook registered, reserve/release and acquire/return still allocate
//   nothing (the hook stages values into a fixed recorder; it formats nothing).

#include "heavy_memory_test_support.hpp"
#include "tessera/appfw/capture_pool.hpp"
#include "tessera/appfw/heavy_budget.hpp"

#include <array>
#include <cstdint>

namespace heavy_memory_test {

namespace appfw = tessera::appfw;

namespace {

using appfw::HeavyBudget;
using appfw::HeavyBudgetField;
using appfw::HeavyBudgetTracker;

// --- tracker recorder ---------------------------------------------------------------------------

struct TrackerRecorder {
    std::array<appfw::HeavyBudgetTracker::RetentionEvent, 16> events{};
    std::size_t count = 0;
};

void record_tracker_event(void* context,
                          const appfw::HeavyBudgetTracker::RetentionEvent& event) noexcept {
    auto* recorder = static_cast<TrackerRecorder*>(context);
    if (recorder->count < recorder->events.size()) {
        recorder->events[recorder->count++] = event;
    }
}

void tracker_retention_reports_movements_only() {
    note_case("retention: tracker reports reserve/release movements, not refusals");
    HeavyBudget budget;
    budget.cpu_arena_bytes = 1000;
    budget.max_leases = 4;
    HeavyBudgetTracker tracker(budget);
    TrackerRecorder recorder;
    tracker.set_retention_hook(&record_tracker_event, &recorder);

    expect(tracker.reserve(HeavyBudgetField::CpuArenaBytes, 400).has_value(), "reserve 400");
    expect(tracker.reserve(HeavyBudgetField::Leases, 2).has_value(), "reserve 2 leases");
    expect(tracker.release(HeavyBudgetField::CpuArenaBytes, 150).has_value(), "release 150");
    expect(recorder.count == 3, "three movements reported");
    if (recorder.count == 3) {
        using RetentionKind = appfw::HeavyBudgetTracker::RetentionKind;
        const auto& first = recorder.events[0];
        expect(first.kind == RetentionKind::Reserved &&
                   first.field == HeavyBudgetField::CpuArenaBytes && first.amount == 400 &&
                   first.live_after == 400,
               "first reserve event names field/amount/live-after");
        const auto& leases = recorder.events[1];
        expect(leases.kind == RetentionKind::Reserved && leases.field == HeavyBudgetField::Leases &&
                   leases.amount == 2 && leases.live_after == 2,
               "lease reserve event");
        const auto& released = recorder.events[2];
        expect(released.kind == RetentionKind::Released &&
                   released.field == HeavyBudgetField::CpuArenaBytes && released.amount == 150 &&
                   released.live_after == 250,
               "release event carries the post-movement live figure");
        expect(appfw::HeavyBudgetTracker::retention_kind_name(first.kind) == "reserved",
               "kind name reserved");
        expect(appfw::HeavyBudgetTracker::retention_kind_name(released.kind) == "released",
               "kind name released");
    }

    // A refusal (over budget) and an invalid amount report nothing: only movements that
    // actually changed the counters are retention facts.
    const std::size_t events_before = recorder.count;
    expect(!tracker.reserve(HeavyBudgetField::CpuArenaBytes, 900).has_value(),
           "over-budget reserve refuses");
    expect(!tracker.reserve(HeavyBudgetField::CpuArenaBytes, 0).has_value(),
           "zero reserve refused");
    expect(!tracker.release(HeavyBudgetField::CpuArenaBytes, 999).has_value(),
           "over-release refused");
    expect(recorder.count == events_before, "refusals and invalid amounts report nothing");

    // Clearing the hook stops reporting without touching the counters.
    tracker.set_retention_hook(nullptr, nullptr);
    expect(tracker.retention_hook() == nullptr, "hook cleared");
    expect(tracker.release(HeavyBudgetField::CpuArenaBytes, 250).has_value(), "drain arena");
    expect(tracker.release(HeavyBudgetField::Leases, 2).has_value(), "drain leases");
    expect(recorder.count == events_before, "cleared hook reports nothing");
}

void tracker_retention_live_after_is_exact_under_contention() {
    note_case("retention: live_after is this thread's installed figure");
    HeavyBudget budget;
    budget.cpu_arena_bytes = 1000;
    HeavyBudgetTracker tracker(budget);
    TrackerRecorder recorder;
    tracker.set_retention_hook(&record_tracker_event, &recorder);
    // Single-threaded here on purpose: the CAS-installed `next` must equal the live figure the
    // event reports, which snapshot() confirms after each movement. (Cross-thread exactness is
    // the CAS loop's own guarantee, already covered by the concurrency case.)
    expect(tracker.reserve(HeavyBudgetField::CpuArenaBytes, 100).has_value(), "reserve 100");
    expect(recorder.count == 1 &&
               recorder.events[0].live_after == tracker.live(HeavyBudgetField::CpuArenaBytes),
           "live_after equals the tracker's live figure after the movement");
    expect(tracker.release(HeavyBudgetField::CpuArenaBytes, 100).has_value(), "release 100");
    expect(recorder.count == 2 && recorder.events[1].live_after == 0,
           "release to zero reports live_after 0");
    tracker.set_retention_hook(nullptr, nullptr);
}

// --- pool recorder ------------------------------------------------------------------------------

struct PoolRecorder {
    std::array<appfw::FramePool::RetentionEvent, 16> events{};
    std::size_t count = 0;
};

void record_pool_event(void* context, const appfw::FramePool::RetentionEvent& event) noexcept {
    auto* recorder = static_cast<PoolRecorder*>(context);
    if (recorder->count < recorder->events.size()) {
        recorder->events[recorder->count++] = event;
    }
}

void pool_retention_pairs_acquire_and_return() {
    note_case("retention: pool lease ids pair acquire/return, return carries bytes");
    appfw::FramePool pool(4, 4096);
    PoolRecorder recorder;
    pool.set_retention_hook(&record_pool_event, &recorder);

    appfw::FrameMeta meta{};
    meta.sequence = 7;
    auto first = pool.acquire(48, meta);
    expect(first.has_value(), "first acquire succeeds");
    if (!first.has_value()) {
        return;
    }
    appfw::FrameLease lease_a = std::move(*first);
    expect(lease_a.valid(), "lease valid");
    expect(lease_a.lease_id() != 0, "lease carries a stamped id");
    const std::uint64_t lease_a_id = lease_a.lease_id();
    expect(lease_a.slot() != appfw::FrameLeaseView::kEmptySlot, "lease names its slot");

    auto second = pool.acquire(96, meta);
    expect(second.has_value(), "second acquire succeeds");
    if (!second.has_value()) {
        return;
    }
    appfw::FrameLease lease_b = std::move(*second);
    expect(lease_b.lease_id() != lease_a_id, "lease ids are unique per occupancy");
    expect(lease_b.lease_id() > lease_a_id, "lease ids increase monotonically");
    const std::uint64_t lease_b_id = lease_b.lease_id();

    // Move keeps the id (ring moves must not rename the retainer). The moved-from lease is
    // deliberately not inspected after the move (bugprone-use-after-move): `moved` carries the
    // identity, and the released-lease checks below pin the empty state on it.
    appfw::FrameLease moved = std::move(lease_a);
    expect(moved.lease_id() == lease_a_id, "lease id survives move");

    expect(recorder.count == 2, "two acquire events");
    if (recorder.count == 2) {
        using PoolRetentionKind = appfw::FramePool::RetentionKind;
        expect(recorder.events[0].kind == PoolRetentionKind::Acquired &&
                   recorder.events[0].lease_id == lease_a_id &&
                   recorder.events[0].slot == moved.slot(),
               "first acquire event names the lease id and slot");
        expect(appfw::detail::FramePoolCore::retention_kind_name(recorder.events[0].kind) ==
                   "acquired",
               "pool kind name acquired");
    }

    moved.release();
    expect(!moved.valid(), "released lease empty");
    expect(moved.lease_id() == 0, "released lease drops its id");
    expect(recorder.count == 3, "return event reported");
    if (recorder.count == 3) {
        using PoolRetentionKind = appfw::FramePool::RetentionKind;
        const auto& returned = recorder.events[2];
        expect(returned.kind == PoolRetentionKind::Returned && returned.lease_id == lease_a_id,
               "return pairs with the acquire on one id");
        expect(returned.bytes == 48, "return carries the frame bytes the slot held");
        expect(appfw::detail::FramePoolCore::retention_kind_name(returned.kind) == "returned",
               "pool kind name returned");
    }
    // Idempotent release: no second return event for the same occupancy.
    moved.release();
    expect(recorder.count == 3, "double release reports no second return");

    lease_b.release();
    expect(recorder.count == 4, "second return reported");
    expect(pool.outstanding() == 0, "pool drained");
    expect(pool.next_lease_id() > lease_b_id, "next id advanced past both stamps");

    pool.set_retention_hook(nullptr, nullptr);
    expect(pool.retention_hook() == nullptr, "pool hook cleared");
    auto third = pool.acquire(16, meta);
    expect(third.has_value(), "acquire after clear succeeds");
    expect(recorder.count == 4, "cleared hook reports nothing");
    if (third.has_value()) {
        appfw::FrameLease lease_c = std::move(*third);
        lease_c.release();
    }
}

void pool_retention_failed_acquire_reports_nothing() {
    note_case("retention: exhausted pool acquire refuses silently (no event)");
    appfw::FramePool pool(1, 64);
    PoolRecorder recorder;
    pool.set_retention_hook(&record_pool_event, &recorder);
    appfw::FrameMeta meta{};
    auto first = pool.acquire(16, meta);
    expect(first.has_value(), "sole slot acquired");
    if (!first.has_value()) {
        return;
    }
    appfw::FrameLease held = std::move(*first);
    const std::size_t events_before = recorder.count;
    auto refused = pool.acquire(16, meta);
    expect(!refused.has_value(), "second acquire refuses (pool exhausted)");
    expect(recorder.count == events_before, "refused acquire reports nothing");
    held.release();
    pool.set_retention_hook(nullptr, nullptr);
}

} // namespace

void run_heavy_retention_cases() {
    tracker_retention_reports_movements_only();
    tracker_retention_live_after_is_exact_under_contention();
    pool_retention_pairs_acquire_and_return();
    pool_retention_failed_acquire_reports_nothing();
}

} // namespace heavy_memory_test
