// SPDX-License-Identifier: MIT
//
// I/O health, back-pressure and OS priority hints (issue #1859, ADR-147 decisions 3 and 5).
//
// Determinism: the age/congestion cases drive `ManualIoExecutor` under a `ManualClock`, so every
// transition is an explicit `advance` rather than a sleep. The production cases use latches and
// bounded `wait_for`/spin guards only against a hang; the priority hint runs through an injected
// fake so these tests never call the OS.

#include "tessera/diagnostics/metrics.hpp"
#include "tessera/hal/io_priority.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/diagnostics.hpp"
#include "tessera/runtime/manual_io_executor.hpp"
#include "tessera/runtime/worker_io_executor.hpp"
#include "tessera/testing/err_stream.hpp"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <future>
#include <string_view>
#include <thread>
#include <utility>

namespace {

using tessera::diagnostics::MetricsRegistry;
using tessera::hal::IoPriorityClass;
using tessera::hal::IoPriorityHints;
using tessera::runtime::CompletionPriority;
using tessera::runtime::CompletionQueue;
using tessera::runtime::IoCongestion;
using tessera::runtime::IoHealthMetrics;
using tessera::runtime::IoLane;
using tessera::runtime::IoTask;
using tessera::runtime::ManualClock;
using tessera::runtime::ManualIoExecutor;
using tessera::runtime::WorkerIoExecutor;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "io_health: " << message << "\n";
    }
    return condition;
}

template<typename Predicate> bool wait_until(Predicate done) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!done() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::yield();
    }
    return done();
}

std::uint64_t metric_value(const MetricsRegistry& registry, std::string_view name) {
    for (const tessera::diagnostics::MetricSample& sample : registry.snapshot()) {
        if (sample.name == name) {
            return sample.value;
        }
    }
    return static_cast<std::uint64_t>(-1);
}

// Oldest-pending age and the congestion transitions it produces, all under a ManualClock.
bool manual_age_and_congestion() {
    ManualClock clock(0.0);
    ManualIoExecutor executor(4, 4, &clock);

    // One interactive task admitted out of four slots: the fraction rung is below half, so the lane
    // starts Normal and only age moves it.
    bool ok =
        expect(executor.post(IoTask{[] {}, {}, IoLane::Interactive}), "the first task is admitted");
    tessera::runtime::IoHealth health = executor.health();
    ok = expect(health.interactive.pending == 1 && health.interactive.oldest_age_seconds == 0.0 &&
                    health.interactive.congestion == IoCongestion::Normal,
                "a fresh task is Normal with zero age") &&
         ok;

    clock.advance(0.5);
    health = executor.health();
    ok = expect(health.interactive.oldest_age_seconds == 0.5 &&
                    health.interactive.congestion == IoCongestion::Normal,
                "half a second is still Normal") &&
         ok;

    clock.advance(0.5);
    health = executor.health();
    ok = expect(health.interactive.oldest_age_seconds == 1.0 &&
                    health.interactive.congestion == IoCongestion::Elevated,
                "the 1 s threshold makes the lane Elevated") &&
         ok;

    clock.advance(4.0);
    health = executor.health();
    ok = expect(health.interactive.oldest_age_seconds == 5.0 &&
                    health.interactive.congestion == IoCongestion::Saturated,
                "the 5 s threshold makes the lane Saturated") &&
         ok;
    // The other lane is independent and empty.
    ok = expect(health.background.pending == 0 &&
                    health.background.congestion == IoCongestion::Normal,
                "the empty background lane stays Normal") &&
         ok;

    // Running the task releases it: Normal again, and the lane stats agree with the bound.
    ok = expect(executor.run_one(), "the admitted task runs") && ok;
    health = executor.health();
    ok = expect(health.interactive.pending == 0 && health.interactive.oldest_age_seconds == 0.0 &&
                    health.interactive.congestion == IoCongestion::Normal,
                "an empty lane reports Normal") &&
         ok;

    // A full lane is Saturated by count even at zero age.
    for (int i = 0; i < 4; ++i) {
        ok = expect(executor.post(IoTask{[] {}, {}, IoLane::Background}),
                    "the background lane fills to its bound") &&
             ok;
    }
    health = executor.health();
    ok = expect(health.background.pending == 4 &&
                    health.background.congestion == IoCongestion::Saturated &&
                    executor.lane_stats(IoLane::Background).capacity == 4,
                "a lane at its bound is Saturated regardless of age") &&
         ok;
    (void)executor.clear();
    return ok;
}

// A fake provider so the test observes the seam's calls without touching the OS.
class FakeIoPriorityHints final : public IoPriorityHints {
public:
    [[nodiscard]] bool set_thread_class(IoPriorityClass hint) noexcept override {
        if (hint == IoPriorityClass::Background) {
            background_calls.fetch_add(1, std::memory_order_relaxed);
        } else {
            normal_calls.fetch_add(1, std::memory_order_relaxed);
        }
        return succeed.load(std::memory_order_relaxed);
    }

    std::atomic<int> background_calls{0};
    std::atomic<int> normal_calls{0};
    std::atomic<bool> succeed{true};
};

WorkerIoExecutor::Config hint_config(IoPriorityHints* hints) {
    WorkerIoExecutor::Config config;
    config.max_in_flight = 1;
    config.workers = 1;
    config.queue_capacity = 4;
    config.background_max_in_flight = 1;
    config.background_workers = 2;
    config.background_queue_capacity = 4;
    config.shutdown_deadline_seconds = 5.0;
    config.background_priority_hints = hints;
    return config;
}

// The hint is applied once per background worker and never to an interactive worker; a refusal is
// counted and never breaks the lane.
bool priority_hint_seam() {
    CompletionQueue queue(64);
    FakeIoPriorityHints hints;
    bool ok = true;
    {
        WorkerIoExecutor executor(queue, hint_config(&hints));
        ok = expect(wait_until([&] { return hints.background_calls.load() == 2; }),
                    "each background worker applied the hint once") &&
             ok;
        std::promise<void> ran;
        auto ran_future = ran.get_future();
        ok = expect(executor.post(IoTask{[&] { ran.set_value(); }, {}, IoLane::Background}),
                    "background work is still accepted") &&
             ok;
        ok = expect(ran_future.wait_for(std::chrono::seconds(10)) == std::future_status::ready,
                    "the background task ran") &&
             ok;
        ok = expect(hints.normal_calls.load() == 0, "the interactive workers got no hint") && ok;
        ok = expect(executor.stats().background.priority_hint_failures == 0,
                    "a successful hint counts no failure") &&
             ok;
        (void)executor.shutdown();
    }
    {
        FakeIoPriorityHints failing;
        failing.succeed.store(false);
        WorkerIoExecutor executor(queue, hint_config(&failing));
        ok = expect(wait_until(
                        [&] { return executor.stats().background.priority_hint_failures == 2; }),
                    "a refused hint is counted once per worker") &&
             ok;
        ok = expect(failing.background_calls.load() == 2 && failing.normal_calls.load() == 0,
                    "only the background workers were tried") &&
             ok;
        (void)executor.shutdown();
    }
    return ok;
}

// A full CompletionQueue drops the completion of a body that already ran: the drop is counted and
// published, and a continuous writer sees the lane's back-pressure rather than silence.
bool dropped_completion_and_backpressure() {
    CompletionQueue queue(1);
    WorkerIoExecutor executor(queue, hint_config(nullptr));
    bool ok =
        expect(queue.post(CompletionPriority::Visible, [] {}), "the completion queue is filled");
    std::promise<void> body_ran;
    auto body_future = body_ran.get_future();
    std::atomic<bool> dropped_completion_ran{false};
    ok = expect(executor.post(IoTask{
                    [&] { body_ran.set_value(); },
                    [&] { dropped_completion_ran = true; },
                    IoLane::Background,
                }),
                "the background body is accepted") &&
         ok;
    ok = expect(body_future.wait_for(std::chrono::seconds(10)) == std::future_status::ready,
                "the body ran") &&
         ok;
    ok = expect(wait_until([&] { return executor.stats().background.completions_dropped == 1; }),
                "the refused completion is counted") &&
         ok;
    ok = expect(!dropped_completion_ran.load(), "the dropped completion never ran") && ok;

    MetricsRegistry registry;
    IoHealthMetrics metrics(registry);
    metrics.publish(executor);
    ok = expect(metric_value(registry, "io.background.completions_dropped") == 1,
                "the drop is published as a diagnostics counter") &&
         ok;
    ok = expect(metric_value(registry, "io.background.pending") == 0,
                "the pending gauge follows the released slot") &&
         ok;

    // Drain the filler so the next task's completion is delivered.
    (void)queue.run(8);

    // Back-pressure: hold the only background slot and confirm the next post is refused and
    // reported instead of vanishing.
    std::promise<void> started;
    std::promise<void> release;
    auto started_future = started.get_future();
    auto release_future = release.get_future();
    ok = expect(executor.post(IoTask{
                    [&] {
                        started.set_value();
                        release_future.wait();
                    },
                    {},
                    IoLane::Background,
                }),
                "the blocking background task is accepted") &&
         ok;
    ok = expect(started_future.wait_for(std::chrono::seconds(10)) == std::future_status::ready,
                "the blocking task started") &&
         ok;

    bool refused = false;
    for (int attempt = 0; attempt < 8 && !refused; ++attempt) {
        refused = !executor.post(IoTask{[] {}, {}, IoLane::Background});
    }
    ok = expect(refused, "a continuous writer is refused when the lane is saturated") && ok;
    const WorkerIoExecutor::Stats stats = executor.stats();
    ok = expect(stats.background.rejected >= 1,
                "the refused post is counted on the background lane") &&
         ok;
    const tessera::runtime::IoHealth health = executor.health();
    ok = expect(health.background.pending == 1 &&
                    health.background.congestion == IoCongestion::Saturated,
                "the lane reports Saturated while its only slot is held") &&
         ok;

    metrics.publish(executor);
    ok = expect(metric_value(registry, "io.background.rejected") == stats.background.rejected,
                "the refusal is published, not silent") &&
         ok;
    ok = expect(metric_value(registry, "io.background.congestion") ==
                    static_cast<std::uint64_t>(IoCongestion::Saturated),
                "the congestion gauge names the state") &&
         ok;

    release.set_value();
    ok = expect(wait_until([&] { return executor.stats().background.in_flight == 0; }),
                "the released task frees its slot") &&
         ok;
    (void)queue.run(8);
    ok = expect(executor.shutdown() == tessera::runtime::ShutdownOutcome::Drained,
                "the executor drained") &&
         ok;
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = manual_age_and_congestion() && ok;
    ok = priority_hint_seam() && ok;
    ok = dropped_completion_and_backpressure() && ok;
    if (!ok) {
        tessera::testing::err() << "io_health: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "io_health: ok\n";
    return 0;
}
