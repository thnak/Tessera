// SPDX-License-Identifier: MIT

#include "tessera/detail/aligned_alloc.hpp"
#include "tessera/diagnostics/metrics.hpp"
#include "tessera/runtime/diagnostics.hpp"
#include "tessera/runtime/io_task_executor.hpp"
#include "tessera/runtime/manual_io_executor.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string_view>
#include <utility>

namespace {

std::size_t g_allocation_count = 0;

} // namespace

// The repo's deterministic hot-path allocation proof (see `chart_node_allocation.cpp`): a replaced
// global operator new counts, so a window across a tick must not move.
void* operator new(std::size_t size) {
    ++g_allocation_count;
    if (void* const memory = std::malloc(size == 0 ? 1 : size)) {
        return memory;
    }
    throw std::bad_alloc();
}

void* operator new(std::size_t size, std::align_val_t alignment) {
    ++g_allocation_count;
    return tessera::detail::aligned_allocate(size, alignment);
}

void operator delete(void* pointer) noexcept {
    std::free(pointer);
}

void operator delete(void* pointer, std::size_t /*size*/) noexcept {
    std::free(pointer);
}

void operator delete(void* pointer, std::align_val_t) noexcept {
    tessera::detail::aligned_release(pointer);
}

void operator delete(void* pointer, std::size_t /*size*/, std::align_val_t) noexcept {
    tessera::detail::aligned_release(pointer);
}

void* operator new[](std::size_t size) {
    return ::operator new(size);
}

void operator delete[](void* pointer) noexcept {
    std::free(pointer);
}

void operator delete[](void* pointer, std::size_t /*size*/) noexcept {
    std::free(pointer);
}

void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    try {
        return ::operator new(size);
    } catch (...) {
        return nullptr;
    }
}
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
    try {
        return ::operator new(size);
    } catch (...) {
        return nullptr;
    }
}

namespace {

using tessera::diagnostics::MetricsRegistry;
using tessera::runtime::IoCongestion;
using tessera::runtime::IoHealth;
using tessera::runtime::IoHealthMetrics;
using tessera::runtime::IoLane;
using tessera::runtime::IoLaneStats;
using tessera::runtime::IoTask;
using tessera::runtime::ManualIoExecutor;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "runtime_loop: " << message << "\n";
    }
    return condition;
}

bool near(double value, double expected, double tolerance = 1.0e-9) {
    return std::abs(value - expected) <= tolerance;
}

// Counts the queries `IoHealthMetrics::publish` makes so the test can prove exactly one publish
// per tick without a second clock or a wall-clock observation.
class CountingExecutor final : public tessera::runtime::IoTaskExecutor {
public:
    explicit CountingExecutor(ManualIoExecutor& inner)
        : inner_(&inner) {}

    bool post(IoTask task) override {
        return inner_->post(std::move(task));
    }
    [[nodiscard]] std::size_t capacity() const noexcept override {
        return inner_->capacity();
    }
    [[nodiscard]] std::size_t capacity(IoLane lane) const noexcept override {
        return inner_->capacity(lane);
    }
    [[nodiscard]] IoHealth health() const override {
        ++health_calls;
        return inner_->health();
    }
    [[nodiscard]] IoLaneStats lane_stats(IoLane lane) const override {
        ++lane_stats_calls;
        return inner_->lane_stats(lane);
    }

    mutable std::size_t health_calls = 0;
    mutable std::size_t lane_stats_calls = 0;

private:
    ManualIoExecutor* inner_;
};

std::uint64_t metric_value(const MetricsRegistry& registry, std::string_view name) {
    for (const tessera::diagnostics::MetricSample& sample : registry.snapshot()) {
        if (sample.name == name) {
            return sample.value;
        }
    }
    return static_cast<std::uint64_t>(-1);
}

// Issue #1859 / ADR-147 decision 5: the loop is the one tick seam every driver takes, so it
// publishes the executor's hand-driven state exactly once per tick and allocates nothing there.
bool publishes_io_health_once_per_tick() {
    using tessera::runtime::FixedStepConfig;
    using tessera::runtime::ManualClock;
    using tessera::runtime::RuntimeLoop;
    using tessera::runtime::RuntimeLoopConfig;

    ManualClock clock(0.0);
    ManualIoExecutor inner(4, 4, &clock);
    CountingExecutor executor(inner);
    MetricsRegistry registry;
    IoHealthMetrics metrics(registry);
    RuntimeLoopConfig config;
    config.fixed_step = FixedStepConfig{60.0, 250.0, 5, 1.0};
    config.render_on_demand = true;
    RuntimeLoop loop(clock, config);
    loop.set_io_health(&metrics, &executor);

    bool ok = expect(executor.post(IoTask{[] {}, {}, IoLane::Interactive}),
                     "the first interactive task is admitted") &&
              expect(executor.post(IoTask{[] {}, {}, IoLane::Interactive}),
                     "the second interactive task is admitted") &&
              expect(inner.health().interactive.congestion == IoCongestion::Elevated,
                     "two of four slots is Elevated");

    const std::size_t before = g_allocation_count;
    (void)loop.tick();
    const std::size_t after = g_allocation_count;
    ok = expect(after == before, "a tick that publishes I/O health allocates nothing") && ok;

    ok = expect(executor.health_calls == 1 && executor.lane_stats_calls == 2,
                "one health snapshot and one stats read per lane, once per tick") &&
         ok;
    ok = expect(metric_value(registry, "io.interactive.pending") == 2,
                "the pending gauge matches the hand-driven lane") &&
         ok;
    ok = expect(metric_value(registry, "io.interactive.oldest_ms") == 0,
                "a zero-age lane publishes 0 ms") &&
         ok;
    ok = expect(metric_value(registry, "io.interactive.congestion") ==
                    static_cast<std::uint64_t>(IoCongestion::Elevated),
                "the congestion gauge names the state") &&
         ok;
    ok = expect(metric_value(registry, "io.background.pending") == 0,
                "the untouched lane publishes 0") &&
         ok;

    (void)loop.tick();
    ok = expect(executor.health_calls == 2 && executor.lane_stats_calls == 4,
                "each tick publishes exactly once") &&
         ok;

    clock.advance(1.0);
    (void)loop.tick();
    ok = expect(metric_value(registry, "io.interactive.oldest_ms") == 1000,
                "the oldest-pending age follows the ManualClock") &&
         ok;
    ok = expect(metric_value(registry, "io.interactive.pending") == 2,
                "the pending count is unchanged by the clock") &&
         ok;

    // A ManualIoExecutor is drained by the test; the next tick publishes the released slot.
    ok = expect(inner.run_one(), "the first task runs") && ok;
    (void)loop.tick();
    ok = expect(metric_value(registry, "io.interactive.pending") == 1,
                "the next tick publishes the released slot") &&
         ok;

    // Detaching freezes publication; reattaching catches the registry up.
    loop.set_io_health(nullptr, nullptr);
    const std::size_t calls = executor.health_calls;
    ok = expect(inner.run_one(), "the second task runs") && ok;
    (void)loop.tick();
    ok = expect(executor.health_calls == calls, "a detached publisher is not queried") && ok;
    ok = expect(metric_value(registry, "io.interactive.pending") == 1,
                "a detached publisher leaves the last published value") &&
         ok;
    loop.set_io_health(&metrics, &executor);
    (void)loop.tick();
    ok = expect(metric_value(registry, "io.interactive.pending") == 0,
                "reattaching publishes the drained lane") &&
         ok;
    ok = expect(executor.health_calls == calls + 1, "reattaching resumes one publish per tick") &&
         ok;

    // A saturated lane is published as such.
    for (int index = 0; index < 4; ++index) {
        ok = expect(executor.post(IoTask{[] {}, {}, IoLane::Interactive}),
                    "the interactive lane fills to its bound") &&
             ok;
    }
    (void)loop.tick();
    ok = expect(metric_value(registry, "io.interactive.congestion") ==
                    static_cast<std::uint64_t>(IoCongestion::Saturated),
                "the saturated gauge is published") &&
         ok;
    return ok;
}

} // namespace

int main() {
    using tessera::runtime::FixedStepConfig;
    using tessera::runtime::ManualClock;
    using tessera::runtime::RuntimeLoop;
    using tessera::runtime::RuntimeLoopConfig;

    if (!publishes_io_health_once_per_tick()) {
        std::fprintf(stderr, "runtime_loop: FAILED (io health publication)\n");
        return 99;
    }

    ManualClock clock;
    RuntimeLoop loop(clock, RuntimeLoopConfig{FixedStepConfig{60.0, 250.0, 5, 1.0}, true});

    auto tick = loop.tick();
    if (!expect(tick.steps == 0, "first tick has no delta") ||
        !expect(!tick.should_render, "first on-demand tick is idle")) {
        return 1;
    }

    clock.advance(1.0 / 60.0);
    tick = loop.tick();
    if (!expect(tick.steps == 1, "clock delta advances one step") ||
        !expect(!tick.should_render, "simulation step alone does not render")) {
        return 2;
    }

    loop.mark_render_dirty();
    tick = loop.tick();
    if (!expect(tick.should_render, "dirty render request")) {
        return 3;
    }
    tick = loop.tick();
    if (!expect(tick.should_render, "dirty render request persists")) {
        return 4;
    }

    loop.clear_render_dirty();
    tick = loop.tick();
    if (!expect(!tick.should_render, "cleared dirty request")) {
        return 5;
    }

    loop.request_frame();
    tick = loop.tick();
    if (!expect(tick.should_render, "explicit frame request")) {
        return 6;
    }
    tick = loop.tick();
    if (!expect(!tick.should_render, "explicit frame request is one-shot")) {
        return 7;
    }

    loop.set_continuous(true);
    tick = loop.tick();
    if (!expect(tick.should_render, "continuous mode renders")) {
        return 8;
    }

    loop.set_continuous(false);
    loop.set_render_on_demand(false);
    tick = loop.tick();
    if (!expect(tick.should_render, "non-on-demand mode renders")) {
        return 9;
    }

    loop.set_render_on_demand(true);
    loop.mark_render_dirty();
    loop.reset();
    if (!expect(!loop.should_render(), "reset clears wake state")) {
        return 10;
    }

    tick = loop.tick();
    if (!expect(tick.steps == 0, "first tick after reset only anchors the clock")) {
        return 11;
    }
    clock.advance(1.0);
    tick = loop.tick();
    if (!expect(tick.steps == 5, "reset re-anchors the clock") ||
        !expect(tick.dropped_backlog, "long pause drops backlog") ||
        !expect(near(tick.alpha, 1.0), "backlog alpha is clamped")) {
        return 12;
    }

    tessera::testing::out() << "runtime_loop: ok\n";
    return 0;
}
