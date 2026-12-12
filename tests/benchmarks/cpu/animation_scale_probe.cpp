// SPDX-License-Identifier: MIT
//
// Pinned animation-scaling evidence (Campaign Phase 1, backlog P3). Rows, each a function of the
// number of animations alive: active_scaling (N running infinite transform animations; one mover
// already costs 3 allocs/tick per tests/golden/perf/alloc_budget.json animated/idle), held_scaling
// (N settled fill:forwards behind one mover -- tick() re-samples every settled entry every frame,
// src/ui/animation/runtime.cpp), paused_scaling (N paused behind one mover; skipped by the advance
// loop but still sampled), control_ops (pause/stop/restart of one target among E entries; every op
// scans the lists linearly, runtime.cpp), and sample_window (sanity: many small dt steps land on
// the single-tick value, mid-iteration so an infinite animation's wrap cannot mask drift).
//
// The probe drives AnimationRuntime directly, not a whole AppHost frame: a frame would add
// style/layout/paint machinery whose cost does not vary here. dt comes from a ManualClock advanced
// by a fixed step, so the elapsed sequence is deterministic; only the µs medians depend on the
// wall clock and nothing asserts on them. Allocation counts come from a replaced global operator
// new (copied from tests/benchmarks/memory/alloc_per_frame_tests.cpp), switched on only around
// the measured region and exact for a given binary: the probe fails if a measured tick's count
// differs between ticks or a tick returns a sample count other than the entries built.
//
// No GPU, window, font or network. Usage: animation_scale_probe [N ...] replaces the default grid
// (control_ops skips counts below 100, where a linear scan is under the timer noise floor).

// Same -Wmismatched-new-delete suppression as alloc_per_frame_tests.cpp: GCC -O3 inlines the
// malloc/free pair into make_unique and flags the free inside operator delete.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif

#include "tessera/detail/aligned_alloc.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/ui/animation/runtime.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string>
#include <utility>
#include <vector>

namespace {

bool g_counting = false;
std::size_t g_allocations = 0;

void count(std::size_t /*size*/) {
    if (g_counting) {
        ++g_allocations;
    }
}

// Counts allocations between construction and destruction. The saving is a stack value, so the
// guard itself never allocates inside the measured region.
class CountingGuard {
public:
    CountingGuard()
        : saved_(g_allocations) {
        g_counting = true;
    }
    ~CountingGuard() {
        g_counting = false;
    }

    CountingGuard(const CountingGuard&) = delete;
    CountingGuard& operator=(const CountingGuard&) = delete;

    [[nodiscard]] std::size_t allocations() const {
        return g_allocations - saved_;
    }

private:
    std::size_t saved_ = 0;
};

using tessera::ui::animation::AnimationId;
using tessera::ui::animation::AnimationInput;
using tessera::ui::animation::AnimationRuntime;
using tessera::ui::animation::AnimationTickResult;
using tessera::ui::animation::FillMode;
using tessera::ui::animation::KeyframeTiming;
using tessera::ui::style::Declaration;
using tessera::ui::style::KeyframeBlock;
using tessera::ui::style::KeyframeStep;

[[noreturn]] void fail(const char* what, std::size_t n, std::size_t got, std::size_t want) {
    std::fprintf(stderr, "animation_scale_probe: %s at n=%zu (got %zu, want %zu)\n", what, n, got,
                 want);
    std::exit(1);
}

Declaration declaration(const char* property, const char* value) {
    return Declaration{std::string(property), std::string(value), false, 0};
}

// A two-step opacity fade. Every start builds its own block, so setup allocation never leaks
// into a measured region.
KeyframeBlock opacity_block() {
    KeyframeBlock block;
    block.name = "fade";
    block.steps.push_back(KeyframeStep{0.0, {declaration("opacity", "0")}});
    block.steps.push_back(KeyframeStep{100.0, {declaration("opacity", "1")}});
    return block;
}

// A two-step transform slide: the interpolated value string is longer than the small-string
// buffer, which is the third allocation in the animated/idle budget row.
KeyframeBlock transform_block() {
    KeyframeBlock block;
    block.name = "slide";
    block.steps.push_back(KeyframeStep{0.0, {declaration("transform", "translateX(0px)")}});
    block.steps.push_back(KeyframeStep{100.0, {declaration("transform", "translateX(40px)")}});
    return block;
}

KeyframeTiming timing(double duration, double iterations, FillMode fill) {
    KeyframeTiming result;
    result.duration = duration;
    result.iterations = iterations;
    result.fill = fill;
    return result;
}

void start_opacity(AnimationRuntime& runtime, std::uint64_t target, double duration,
                   double iterations, FillMode fill, bool paused = false) {
    AnimationInput input;
    input.target = target;
    input.keyframes = opacity_block();
    input.timing = timing(duration, iterations, fill);
    input.paused = paused;
    (void)runtime.start(std::move(input));
}

// The mover every scaling row anchors on: an infinite transform animation, so tick() always has
// live work and never reaches the empty-runtime early path. It is the same animation as the
// animated/idle alloc-budget row.
void start_mover(AnimationRuntime& runtime, std::uint64_t target) {
    AnimationInput input;
    input.target = target;
    input.keyframes = transform_block();
    input.timing = timing(1.0, HUGE_VAL, FillMode::None);
    (void)runtime.start(std::move(input));
}

double median(std::vector<double> values) {
    if (values.empty()) {
        return 0.0;
    }
    const std::size_t mid = values.size() / 2;
    std::nth_element(values.begin(), values.begin() + static_cast<std::ptrdiff_t>(mid),
                     values.end());
    return values[mid];
}

// Times `op` (wall clock, trend-only) and counts its allocations (exact): (µs, allocations).
template<typename Op> std::pair<double, std::size_t> timed(Op&& op) {
    const auto wall0 = std::chrono::steady_clock::now();
    std::size_t allocations = 0;
    {
        const CountingGuard guard;
        op();
        allocations = guard.allocations();
    }
    const double elapsed_us =
        std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - wall0).count();
    return {elapsed_us, allocations};
}

struct ScalingRow {
    std::size_t entries = 0;
    std::size_t allocations_per_tick = 0;
    std::size_t samples_per_tick = 0;
    double median_us_per_tick = 0.0;
};

// Warm-up ticks settle entries, grow the tick vectors to steady capacity and report the first
// held fill; the measured ticks after them must be identical in allocation and sample counts.
constexpr int kWarmupTicks = 4;
constexpr int kMeasuredTicks = 12;
constexpr double kDt = 1.0 / 60.0;

// The common shape of the three scaling rows: `build` starts the entries, ticks are counted once
// steady, and every measured tick must return `expected_samples` samples.
template<typename Build>
ScalingRow measure_scaling(std::size_t entries, Build&& build, std::size_t expected_samples,
                           std::size_t expected_allocations) {
    AnimationRuntime runtime;
    tessera::runtime::ManualClock clock;
    build(runtime);
    std::vector<double> times_us;
    times_us.reserve(static_cast<std::size_t>(kMeasuredTicks));
    std::size_t allocations = 0;
    std::size_t samples = 0;
    // One retained result across every tick (Campaign Phase 2, P3): `tick_into` clears it but
    // keeps its capacity and overwrites slots in place, so a steady tick allocates nothing. The
    // pinned `expected_allocations` is 0 for every scaling row; before P3 the rows were active
    // 2N+1 and held/paused N+3 with the by-value tick (see docs/design/perf-animation-scale.md).
    AnimationTickResult result;
    for (int tick_index = 0; tick_index < kWarmupTicks + kMeasuredTicks; ++tick_index) {
        const bool measured = tick_index >= kWarmupTicks;
        std::pair<double, std::size_t> span{0.0, 0};
        if (measured) {
            span = timed([&] { runtime.tick_into(result, kDt); });
            times_us.push_back(span.first);
        } else {
            runtime.tick_into(result, kDt);
        }
        clock.advance(kDt);
        if (!measured) {
            continue;
        }
        if (tick_index == kWarmupTicks) {
            allocations = span.second;
            samples = result.samples.size();
        }
        if (span.second != allocations) {
            fail("unstable tick allocations", entries, span.second, allocations);
        }
        if (result.samples.size() != expected_samples) {
            fail("sample count", entries, result.samples.size(), expected_samples);
        }
        if (span.second != expected_allocations) {
            fail("tick allocations", entries, span.second, expected_allocations);
        }
    }
    return {entries, allocations, samples, median(times_us)};
}

ScalingRow measure_active(std::size_t n) {
    return measure_scaling(
        n,
        [n](AnimationRuntime& runtime) {
            for (std::size_t i = 0; i < n; ++i) {
                start_mover(runtime, 1000 + i);
            }
        },
        n, 0);
}

ScalingRow measure_held(std::size_t n) {
    return measure_scaling(
        n,
        [n](AnimationRuntime& runtime) {
            start_mover(runtime, 2000);
            // Short forwards fills on distinct targets (a same-target re-start would supersede
            // an earlier fill in start()). The uncounted settle tick finishes them all, so every
            // measured tick re-samples n settled entries behind the mover.
            for (std::size_t i = 0; i < n; ++i) {
                start_opacity(runtime, 2001 + i, 0.01, 1.0, FillMode::Forwards);
            }
            (void)runtime.tick(0.05);
        },
        1 + n, 0);
}

ScalingRow measure_paused(std::size_t n) {
    return measure_scaling(
        n,
        [n](AnimationRuntime& runtime) {
            start_mover(runtime, 3000);
            for (std::size_t i = 0; i < n; ++i) {
                start_opacity(runtime, 3001 + i, 1.0, HUGE_VAL, FillMode::None, /*paused=*/true);
            }
        },
        1 + n, 0);
}

#include "animation_scale_probe_rows.hpp"

void print_scaling(const char* family, const ScalingRow& row) {
    std::printf("%s entries=%zu allocs_per_tick=%zu samples_per_tick=%zu median_us_per_tick=%.3f\n",
                family, row.entries, row.allocations_per_tick, row.samples_per_tick,
                row.median_us_per_tick);
    std::printf("animation_scale_probe: %-15s entries=%-5zu allocs/tick=%-6zu us/tick=%.3f\n",
                family, row.entries, row.allocations_per_tick, row.median_us_per_tick);
}

} // namespace

void* operator new(std::size_t size) {
    count(size);
    if (void* pointer = std::malloc(size == 0 ? 1 : size)) {
        return pointer;
    }
    throw std::bad_alloc();
}

void* operator new(std::size_t size, std::align_val_t alignment) {
    count(size);
    return tessera::detail::aligned_allocate(size, alignment);
}

void operator delete(void* pointer, std::align_val_t) noexcept {
    tessera::detail::aligned_release(pointer);
}

void operator delete(void* pointer, std::size_t, std::align_val_t) noexcept {
    tessera::detail::aligned_release(pointer);
}
// Nothrow forms replaced too (stable_sort's scratch buffer): left default, they would come from
// the sanitizer's allocator and mismatch the malloc/free delete under ASan.
void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    count(size);
    return std::malloc(size == 0 ? 1 : size);
}
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
    count(size);
    return std::malloc(size == 0 ? 1 : size);
}
void* operator new[](std::size_t size) {
    return ::operator new(size);
}
void operator delete(void* pointer) noexcept {
    std::free(pointer);
}
void operator delete[](void* pointer) noexcept {
    std::free(pointer);
}
void operator delete(void* pointer, std::size_t) noexcept {
    std::free(pointer);
}
void operator delete[](void* pointer, std::size_t) noexcept {
    std::free(pointer);
}

int main(int argc, char** argv) {
#if !defined(NDEBUG)
    // The µs medians are pinned to an uninstrumented Release build (the uninstrumented_baseline
    // CTest label); a Debug build measures a different claim, so skip (CTest SKIP_RETURN_CODE)
    // instead of printing numbers nobody pinned. Allocation counts would stay exact; the skip is
    // about the timings, same as cpu_benchmark.
    std::printf("animation_scale_probe: SKIP the pinned medians are Release timings and this is a "
                "Debug build\n");
    return 77;
#endif
    std::vector<std::size_t> counts{1, 10, 100, 1000};
    if (argc > 1) {
        counts.clear();
        for (int arg = 1; arg < argc; ++arg) {
            const long parsed = std::strtol(argv[arg], nullptr, 10);
            if (parsed <= 0) {
                std::fprintf(stderr, "animation_scale_probe: count must be positive: %s\n",
                             argv[arg]);
                return 2;
            }
            counts.push_back(static_cast<std::size_t>(parsed));
        }
    }

    std::printf("animation_scale_probe build=Release\n");

    std::printf("-- active_scaling: N infinite transform animations --\n");
    for (const std::size_t n : counts) {
        print_scaling("active_scaling", measure_active(n));
    }
    std::printf("-- held_scaling: N settled forwards fills + 1 active mover --\n");
    for (const std::size_t n : counts) {
        print_scaling("held_scaling", measure_held(n));
    }
    std::printf("-- paused_scaling: N paused entries + 1 active mover --\n");
    for (const std::size_t n : counts) {
        print_scaling("paused_scaling", measure_paused(n));
    }
    std::printf(
        "-- control_ops: pause_target / stop_target / restart(id), victim last started --\n");
    for (const std::size_t n : counts) {
        if (n < 100) {
            continue;
        }
        const ControlRow row = measure_control(n);
        std::printf("control_ops entries=%zu pause_allocs=%zu stop_allocs=%zu restart_allocs=%zu "
                    "pause_us=%.3f stop_us=%.3f restart_us=%.3f\n",
                    row.entries, row.pause_allocations, row.stop_allocations,
                    row.restart_allocations, row.pause_median_us, row.stop_median_us,
                    row.restart_median_us);
        std::printf("animation_scale_probe: control_ops     entries=%-5zu pause_allocs=%-4zu "
                    "stop_allocs=%-4zu restart_allocs=%-4zu pause_us=%.3f stop_us=%.3f "
                    "restart_us=%.3f\n",
                    row.entries, row.pause_allocations, row.stop_allocations,
                    row.restart_allocations, row.pause_median_us, row.stop_median_us,
                    row.restart_median_us);
    }
    std::printf("-- sample_window: 2s opacity animation ticked 1s total, dt accumulation --\n");
    for (const std::size_t steps : {std::size_t{1}, std::size_t{60}, std::size_t{3600}}) {
        const WindowRow row = measure_window(steps);
        std::printf("sample_window steps=%zu final_value=%.9f samples=%zu\n", row.steps,
                    row.final_value, row.samples);
        std::printf("animation_scale_probe: sample_window   steps=%-5zu final=%.9f\n", row.steps,
                    row.final_value);
    }
    return 0;
}
