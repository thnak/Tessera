// SPDX-License-Identifier: MIT
//
// The activity guard beside IdlePolicy (docs/design/appfw-vs-gpui.md section 9 item 4):
// `ActivityRegistry`/`ActivityGuard` refcounted "do not suspend while this runs" holds, and the
// pure join `idle_wait_with_activity_seconds` that shortens the driver park while a hold is
// live. Deterministic: no threads are needed to prove the refcount semantics (the overlay test
// at the end uses two short-lived threads only to prove the counters are atomic-safe under
// contention, with a bounded join - never a wall-clock assertion).

#include "tessera/app/activity_guard.hpp"
#include "tessera/app/idle_policy.hpp"
#include "tessera/diagnostics/log.hpp"
#include "tessera/diagnostics/metrics.hpp"
#include "tessera/runtime/frame_pacer.hpp"
#include "tessera/runtime/timer_queue.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cmath>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

using tessera::app::ActivityGuard;
using tessera::app::ActivityReasonCount;
using tessera::app::ActivityRegistry;
using tessera::app::ActivitySnapshot;
using tessera::app::idle_wait_with_activity_seconds;
using tessera::app::idle_wait_with_timer_seconds;
using tessera::runtime::FramePacer;
using tessera::runtime::FramePacerConfig;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_activity: " << message << "\n";
    }
    return condition;
}

bool near(double lhs, double rhs) {
    return std::fabs(lhs - rhs) <= 1.0e-9;
}

} // namespace

int main() {
    // --- 1. Acquire/release: the running total and the predicate are one atomic pair -----------
    {
        ActivityRegistry registry;
        if (!expect(!registry.has_active() && registry.active_count() == 0,
                    "a fresh registry holds nothing") ||
            !expect(registry.capacity() == ActivityRegistry::kDefaultCapacity,
                    "the default capacity is the documented table size")) {
            return 1;
        }
        {
            ActivityGuard guard = registry.acquire("capture");
            if (!expect(guard.active() && guard.reason() == std::string_view{"capture"},
                        "an acquired guard is active and names its reason") ||
                !expect(registry.has_active() && registry.active_count() == 1,
                        "one held guard makes the registry active") ||
                !expect(registry.acquires() == 1 && registry.releases() == 0,
                        "counters record the acquire")) {
                return 2;
            }
        }
        if (!expect(!registry.has_active() && registry.active_count() == 0 &&
                        registry.held_slots() == 0,
                    "destroying the guard releases the hold") ||
            !expect(registry.acquires() == 1 && registry.releases() == 1,
                    "counters record the release")) {
            return 3;
        }
    }

    // --- 2. Overlapping guards on one reason share a slot; different reasons stack ------------
    {
        ActivityRegistry registry;
        ActivityGuard first = registry.acquire("capture");
        ActivityGuard second = registry.acquire("capture");
        ActivityGuard other = registry.acquire("export");
        if (!expect(registry.active_count() == 3 && registry.held_slots() == 2,
                    "equal reasons share one slot, distinct reasons stack") ||
            !expect(first.active() && second.active() && other.active(),
                    "every guard is independently active")) {
            return 4;
        }
        first.release();
        if (!expect(registry.active_count() == 2 && second.active(),
                    "releasing one sharer keeps the shared slot held")) {
            return 5;
        }
        second.release();
        if (!expect(registry.active_count() == 1 && registry.held_slots() == 1 && other.active(),
                    "the last sharer frees the slot; the other reason survives")) {
            return 6;
        }
        other.release();
        if (!expect(registry.active_count() == 0 && !registry.has_active(),
                    "the last release empties the registry")) {
            return 7;
        }
    }

    // --- 3. release() is idempotent; move transfers the hold exactly once --------------------
    {
        ActivityRegistry registry;
        ActivityGuard guard = registry.acquire("compute");
        guard.release();
        guard.release();
        if (!expect(!guard.active() && registry.active_count() == 0 && registry.releases() == 1,
                    "a second release() drops nothing (idempotent)")) {
            return 8;
        }
        ActivityGuard source = registry.acquire("export");
        const std::uint32_t held_before = registry.active_count();
        ActivityGuard moved = std::move(source);
        // The moved-from guard is only observed through its own member functions (the
        // moved-from state is the assertion).
        // NOLINTNEXTLINE(bugprone-use-after-move): reading moved.active() is the point
        const bool source_inactive = source.active();
        if (!expect(!source_inactive && moved.active() && registry.active_count() == held_before,
                    "moving transfers the hold without changing the count")) {
            return 9;
        }
        source.release();
        if (!expect(registry.active_count() == held_before,
                    "releasing a moved-from guard drops nothing")) {
            return 10;
        }
        ActivityGuard assigned = registry.acquire("capture");
        assigned = std::move(moved);
        if (!expect(assigned.active() && assigned.reason() == std::string_view{"export"} &&
                        registry.active_count() == 1,
                    "move-assignment drops the old hold and takes the new one")) {
            return 11;
        }
        // Self-move-assignment is a no-op (the guard-and-release shape above the
        // `this != &other` check would otherwise drop the hold).
        ActivityGuard& alias = assigned;
        assigned = std::move(alias);
        if (!expect(assigned.active() && registry.active_count() == 1,
                    "self-move-assignment keeps the hold")) {
            return 12;
        }
    }

    // --- 4. Refusals: empty reason and a full table return an inactive guard ------------------
    {
        ActivityRegistry registry(2);
        ActivityGuard unnamed = registry.acquire("");
        if (!expect(!unnamed.active() && registry.refused() == 1 && registry.active_count() == 0,
                    "an empty reason is refused (an unnamed hold cannot be diagnosed)")) {
            return 13;
        }
        ActivityGuard one = registry.acquire("capture");
        ActivityGuard two = registry.acquire("export");
        ActivityGuard third = registry.acquire("compute");
        if (!expect(!third.active() && registry.refused() == 2 && registry.active_count() == 2,
                    "a full table refuses instead of growing")) {
            return 14;
        }
        // A held reason still joins a full table: sharing needs no new slot.
        ActivityGuard sharer = registry.acquire("capture");
        if (!expect(sharer.active() && registry.active_count() == 3,
                    "sharing a held reason succeeds on a full table")) {
            return 15;
        }
        one.release();
        two.release();
        sharer.release();
        ActivityGuard after_drain = registry.acquire("compute");
        if (!expect(after_drain.active() && registry.active_count() == 1,
                    "a drained table accepts new reasons in the freed slots")) {
            return 16;
        }
    }

    // --- 5. A guard released after its registry died settles safely ---------------------------
    {
        ActivityRegistry* registry = new ActivityRegistry(4);
        ActivityGuard guard = registry->acquire("capture");
        const bool was_active = registry->has_active();
        delete registry;
        guard.release();
        guard.release();
        if (!expect(was_active && !guard.active(),
                    "release after the registry died is a safe no-op settle")) {
            return 17;
        }
        // Destroying a still-held guard after the registry died must not touch freed memory:
        // construct, kill the registry, then let the guard destruct.
        ActivityRegistry* second_owner = new ActivityRegistry(4);
        ActivityGuard doomed = second_owner->acquire("export");
        delete second_owner;
        (void)doomed;
        // (doomed destructs at scope exit, after the registry is gone.)
    }

    // --- 6. The park join: a held guard cuts the clamp to the poll, never past a deadline -----
    {
        FramePacer uncapped(FramePacerConfig{0.0});
        const auto due = uncapped.ready(10.0);
        if (!expect(near(idle_wait_with_activity_seconds(due, tessera::runtime::kNoDeadline, false),
                         tessera::app::kMaxIdleWaitSeconds),
                    "nothing held: the full idle clamp (unchanged behaviour)") ||
            !expect(near(idle_wait_with_activity_seconds(due, tessera::runtime::kNoDeadline, true),
                         tessera::app::kActivityPollSeconds),
                    "a held guard cuts the settled park to the activity poll") ||
            !expect(near(idle_wait_with_activity_seconds(due, 0.1, true),
                         tessera::app::kActivityPollSeconds),
                    "the poll wins over a later timer") ||
            !expect(idle_wait_with_activity_seconds(due, 0.0, true) == 0.0,
                    "a due timer still asks for no park under activity") ||
            !expect(near(idle_wait_with_activity_seconds(due, 0.005, true), 0.005),
                    "a nearer timer still wins over the poll")) {
            return 18;
        }
        // With nothing held the join is exactly idle_wait_with_timer_seconds, for every deadline.
        if (!expect(near(idle_wait_with_activity_seconds(due, 0.05, false),
                         idle_wait_with_timer_seconds(due, 0.05)),
                    "inactive join is byte-identical to the timer join")) {
            return 19;
        }
        // A capped pacer deadline nearer than the poll is never lengthened by activity.
        FramePacer capped(FramePacerConfig{60.0});
        capped.present(0.0);
        const auto waiting = capped.ready(0.0); // one interval (1/60 s) out, beyond the poll
        const double interval = capped.interval_seconds();
        if (!expect(
                near(idle_wait_with_activity_seconds(waiting, tessera::runtime::kNoDeadline, true),
                     tessera::app::kActivityPollSeconds),
                "a held guard parks for the poll, not the frame interval") ||
            !expect(
                near(idle_wait_with_activity_seconds(waiting, tessera::runtime::kNoDeadline, false),
                     interval),
                "without a hold the park is the pacer deadline")) {
            return 20;
        }
        // The registry predicate drives the join end to end (the driver wiring in miniature).
        ActivityRegistry registry;
        if (!expect(near(idle_wait_with_activity_seconds(due, tessera::runtime::kNoDeadline,
                                                         registry.has_active()),
                         tessera::app::kMaxIdleWaitSeconds),
                    "empty registry: full clamp")) {
            return 21;
        }
        ActivityGuard guard = registry.acquire("capture");
        if (!expect(near(idle_wait_with_activity_seconds(due, tessera::runtime::kNoDeadline,
                                                         registry.has_active()),
                         tessera::app::kActivityPollSeconds),
                    "held registry: activity poll")) {
            return 22;
        }
        guard.release();
        if (!expect(near(idle_wait_with_activity_seconds(due, tessera::runtime::kNoDeadline,
                                                         registry.has_active()),
                         tessera::app::kMaxIdleWaitSeconds),
                    "released registry: full clamp again (no latch, no hysteresis)")) {
            return 23;
        }
    }

    // --- 7. Snapshot: folded counts, reason list, and the too-small-span rule -----------------
    {
        ActivityRegistry registry;
        ActivityGuard capture_a = registry.acquire("capture");
        ActivityGuard capture_b = registry.acquire("capture");
        ActivityGuard export_guard = registry.acquire("export");

        ActivityReasonCount reasons[4];
        const ActivitySnapshot snap = registry.snapshot(reasons, 4);
        if (!expect(snap.active_count == 3 && snap.capacity == ActivityRegistry::kDefaultCapacity &&
                        snap.reason_count == 2,
                    "the snapshot folds counts and counts distinct reasons") ||
            !expect(reasons[0].reason == std::string_view{"capture"} && reasons[0].holders == 2 &&
                        reasons[1].reason == std::string_view{"export"} && reasons[1].holders == 1,
                    "reasons are listed with their holder counts, in slot order")) {
            (void)capture_a;
            (void)capture_b;
            (void)export_guard;
            return 24;
        }
        // A too-small span still reports the true distinct count.
        ActivityReasonCount one[1];
        const ActivitySnapshot truncated = registry.snapshot(one, 1);
        if (!expect(truncated.reason_count == 2 && truncated.active_count == 3 &&
                        one[0].reason == std::string_view{"capture"},
                    "a truncated span counts every reason but copies what fits")) {
            return 25;
        }
        const ActivitySnapshot folded = registry.snapshot(nullptr, 0);
        if (!expect(folded.reason_count == 2 && folded.active_count == 3,
                    "a null span yields only the folded counts")) {
            return 26;
        }
        capture_a.release();
        capture_b.release();
        const ActivitySnapshot after = registry.snapshot(reasons, 4);
        if (!expect(after.active_count == 1 && after.reason_count == 1 &&
                        after.capacity == ActivityRegistry::kDefaultCapacity,
                    "released reasons leave the snapshot")) {
            return 27;
        }
    }

    // --- 8. Diagnostics: snapshot reads, one bounded log line, metrics gauges ------------------
    {
        tessera::diagnostics::Logger logger;
        tessera::diagnostics::MemoryLogSink sink(8);
        logger.add_sink(sink);
        tessera::diagnostics::MetricsRegistry metrics;
        ActivityRegistry registry(ActivityRegistry::kDefaultCapacity, &logger, &metrics);
        if (!expect(registry.emit_diagnostic() == 1 && sink.records().size() == 1,
                    "emit_diagnostic writes one record through the borrowed logger")) {
            return 28;
        }
        const std::string& first = sink.records().front().message;
        if (!expect(first.find("TESSERA_ACTIVITY") != std::string::npos &&
                        first.find("active=0") != std::string::npos,
                    "the diagnostic names the tag and the empty total")) {
            return 29;
        }
        ActivityGuard guard = registry.acquire("capture");
        ActivityGuard refused = registry.acquire("");
        const auto metric_named = [&metrics](std::string_view wanted_name) {
            const auto samples = metrics.snapshot();
            for (const auto& sample : samples) {
                if (sample.name == wanted_name) {
                    return sample.value;
                }
            }
            return std::uint64_t{0};
        };
        if (!expect(metric_named("app.activity.active") == 1 &&
                        metric_named("app.activity.refused") == 1,
                    "the metrics gauges track the held count and refusals")) {
            return 30;
        }
        ActivityGuard transient = registry.acquire("export");
        transient.release();
        if (!expect(metric_named("app.activity.active") == 1, "a release lowers the held gauge")) {
            return 35;
        }
        if (!expect(registry.emit_diagnostic() == 1 &&
                        sink.records().back().message.find("capture=1") != std::string::npos,
                    "the diagnostic lists held reasons with counts")) {
            return 31;
        }
        (void)guard;
        (void)refused;
        // No logger attached: emit is a silent no-op that still counts nothing.
        ActivityRegistry quiet;
        if (!expect(quiet.emit_diagnostic() == 0, "without a logger nothing is emitted")) {
            return 32;
        }
    }

    // --- 9. Contention smoke: many threads acquiring/releasing one registry settle at zero ----
    // Bounded and joined (no detached threads, no wall-clock assertion): 4 threads x 2000
    // acquire/release pairs across two reasons. The table is large enough that no acquire
    // refuses, so the only acceptable end state is an empty registry with balanced counters.
    {
        ActivityRegistry registry(64);
        constexpr int kThreads = 4;
        constexpr int kPairsPerThread = 2000;
        std::vector<std::thread> workers;
        workers.reserve(kThreads);
        for (int thread_index = 0; thread_index < kThreads; ++thread_index) {
            workers.emplace_back([&registry, thread_index]() {
                const std::string_view reason = thread_index % 2 == 0 ? "capture" : "export";
                for (int iteration = 0; iteration < kPairsPerThread; ++iteration) {
                    ActivityGuard guard = registry.acquire(reason);
                    (void)guard.active();
                    (void)registry.has_active();
                }
            });
        }
        for (auto& worker : workers) {
            worker.join();
        }
        if (!expect(registry.active_count() == 0 && !registry.has_active() &&
                        registry.held_slots() == 0,
                    "contended acquire/release settles to an empty registry") ||
            !expect(registry.acquires() == static_cast<std::uint64_t>(kThreads * kPairsPerThread) &&
                        registry.releases() ==
                            static_cast<std::uint64_t>(kThreads * kPairsPerThread) &&
                        registry.refused() == 0,
                    "every contended hold is accounted exactly once")) {
            return 33;
        }
    }

    // --- 10. A last release racing an acquire of the same reason ----------------------------
    // One reason, so every release is a candidate last release while another thread joins the
    // slot. Each round must end empty: a slot freed under a new holder stays counted for ever.
    for (int round = 0; round < 200; ++round) {
        ActivityRegistry registry(4);
        std::vector<std::thread> workers;
        for (int thread_index = 0; thread_index < 4; ++thread_index) {
            workers.emplace_back([&registry]() {
                for (int iteration = 0; iteration < 500; ++iteration) {
                    const ActivityGuard guard = registry.acquire("capture");
                }
            });
        }
        for (auto& worker : workers) {
            worker.join();
        }
        if (!expect(registry.held_slots() == 0 && !registry.has_active(),
                    "a revived slot is not freed under its new holder")) {
            return 34;
        }
    }

    tessera::testing::out() << "app_activity: ok\n";
    return 0;
}
