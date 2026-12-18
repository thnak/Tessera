// SPDX-License-Identifier: MIT
//
// Steady-state allocation proof for the heavy-memory Stage 1/2 types
// (docs/specs/heavy-memory-v1.md section 9: "after warm-up, a running pipeline allocates zero
// on every producer/compute path"). Replaces the global operator new/delete exactly like
// capture_allocation.cpp, so every allocation in this binary is counted and a measured window
// that reports no change really did not allocate.
//
// The contracts under test:
//   * `HeavyBudgetTracker::reserve`/`release` allocate nothing (atomics only);
//   * `PressureRegistry::relieve` allocates nothing on the steady path (the order scratch was
//     sized at construction; registration is the one allocating operation, before the window);
//   * the budgeted capture step (`step_once` with a tracker attached) allocates nothing in
//     steady state - the Stage 2 charging adds no allocation to the frame path;
//   * the retention hooks (gpui-followups slice 1) allocate nothing with a hook registered -
//     the hook stages a value into a fixed recorder, and the tracker/pool move no memory to
//     report the movement.

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif

#include "capture_test_support.hpp"
#include "heavy_memory_test_support.hpp"
#include "tessera/appfw/capture_pressure_host.hpp"
#include "tessera/appfw/heavy_budget.hpp"
#include "tessera/appfw/pressure_recovery.hpp"
#include "tessera/appfw/pressure_registry.hpp"
#include "tessera/detail/aligned_alloc.hpp"

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>

namespace appfw = tessera::appfw;

namespace {

std::size_t g_allocation_count = 0;
std::size_t g_allocated_bytes = 0;

struct HeapWindow {
    std::size_t allocations = 0;
    std::size_t bytes = 0;
};

[[nodiscard]] HeapWindow heap_window() noexcept {
    return HeapWindow{g_allocation_count, g_allocated_bytes};
}

} // namespace

void* operator new(std::size_t size) {
    ++g_allocation_count;
    g_allocated_bytes += size;
    if (void* const memory = std::malloc(size == 0 ? 1 : size)) {
        return memory;
    }
    throw std::bad_alloc();
}

void* operator new(std::size_t size, std::align_val_t alignment) {
    ++g_allocation_count;
    g_allocated_bytes += size;
    return tessera::detail::aligned_allocate(size, alignment);
}

void operator delete(void* pointer, std::align_val_t) noexcept {
    tessera::detail::aligned_release(pointer);
}

void operator delete(void* pointer, std::size_t, std::align_val_t) noexcept {
    tessera::detail::aligned_release(pointer);
}

void* operator new[](std::size_t size) {
    return ::operator new(size);
}

void operator delete[](void* memory) noexcept {
    std::free(memory);
}

void operator delete(void* memory) noexcept {
    std::free(memory);
}

void operator delete(void* memory, std::size_t /*size*/) noexcept {
    std::free(memory);
}

void operator delete[](void* memory, std::size_t /*size*/) noexcept {
    std::free(memory);
}

// The nothrow forms are replaced too: libstdc++'s std::stable_sort takes its scratch buffer from
// `new (std::nothrow)`. Left to the default, that buffer comes from the sanitizer's allocator and
// is released by the malloc/free delete above, an alloc-dealloc mismatch under ASan (issue #1891).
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

namespace heavy_memory_test {

namespace {

using appfw::HeavyBudget;
using appfw::HeavyBudgetField;
using appfw::PressureLevel;

void tracker_paths_allocate_nothing() {
    note_case("allocation: tracker reserve/release allocate nothing");
    HeavyBudget budget;
    budget.cpu_arena_bytes = 100000;
    budget.max_leases = 100;
    appfw::HeavyBudgetTracker tracker(budget);
    const auto result_1 = tracker.reserve(HeavyBudgetField::CpuArenaBytes, 64);
    expect(result_1.has_value(), "warm-up reserve succeeds");
    const auto result_2 = tracker.release(HeavyBudgetField::CpuArenaBytes, 64);
    expect(result_2.has_value(), "budget operation succeeds");
    const HeapWindow before = heap_window();
    for (int index = 0; index < 64; ++index) {
        const auto result_3 = tracker.reserve(HeavyBudgetField::CpuArenaBytes, 128);
        expect(result_3.has_value(), "budget operation succeeds");
        const auto result_4 = tracker.reserve(HeavyBudgetField::Leases, 1);
        expect(result_4.has_value(), "budget operation succeeds");
        const auto result_5 = tracker.release(HeavyBudgetField::Leases, 1);
        expect(result_5.has_value(), "budget operation succeeds");
        const auto result_6 = tracker.release(HeavyBudgetField::CpuArenaBytes, 128);
        expect(result_6.has_value(), "budget operation succeeds");
    }
    const HeapWindow after = heap_window();
    expect(after.allocations == before.allocations && after.bytes == before.bytes,
           "reserve/release allocate nothing");
}

void registry_relieve_allocates_nothing() {
    note_case("allocation: registry relieve allocates nothing on the steady path");
    appfw::PressureRegistry registry(4);
    std::uint64_t live = 100;
    appfw::PressureSink sink;
    sink.name = "steady";
    sink.live_bytes = [&live] { return live; };
    sink.relieve = [&live](appfw::ReclaimRung) {
        const std::uint64_t freed = live;
        live = 0;
        return freed;
    };
    auto reg = registry.register_sink(std::move(sink));
    expect(reg.has_value(), "sink registers before the window");
    (void)registry.relieve(PressureLevel::Advisory); // warm one pass
    live = 100;
    const HeapWindow before = heap_window();
    for (int index = 0; index < 16; ++index) {
        (void)registry.relieve(PressureLevel::High);
        live = 100;
    }
    const HeapWindow after = heap_window();
    expect(after.allocations == before.allocations && after.bytes == before.bytes,
           "relieve allocates nothing after construction");
}

void registry_resume_allocates_nothing() {
    note_case("allocation: registry automatic resume allocates nothing on success");
    appfw::PressureRegistry registry(4);
    appfw::PressureSink sink;
    sink.name = "steady-p3";
    sink.priority = appfw::ReclaimPriority::P3;
    sink.live_bytes = [] { return std::uint64_t{100}; };
    sink.live_reclaimable_bytes = [] { return std::uint64_t{100}; };
    sink.relieve = [](appfw::ReclaimRung) { return std::uint64_t{0}; };
    sink.resume = [](appfw::ReclaimRung) { return true; };
    auto reg = registry.register_sink(std::move(sink));
    expect(reg.has_value(), "sink registers before the window");
    (void)registry.relieve(PressureLevel::High, std::numeric_limits<std::uint64_t>::max(), 0.0);
    (void)registry.resume_one(PressureLevel::Advisory, 1.0, 10.0, 80.0, 10.0); // warm
    const HeapWindow before = heap_window();
    for (int index = 0; index < 16; ++index) {
        (void)registry.relieve(PressureLevel::High, std::numeric_limits<std::uint64_t>::max(),
                               static_cast<double>(index));
        (void)registry.resume_one(PressureLevel::Advisory, static_cast<double>(index) + 1.0, 10.0,
                                  80.0, 10.0);
    }
    const HeapWindow after = heap_window();
    expect(after.allocations == before.allocations && after.bytes == before.bytes,
           "resume_one allocates nothing on the successful steady path");
}

void budgeted_step_allocates_nothing() {
    note_case("allocation: budgeted pipeline step allocates nothing in steady state");
    // Build the budgeted stack (tracker first, pipeline charging it, host adopting it) exactly
    // as the host cases do, outside the measured window.
    HeavyBudget budget;
    budget.cpu_arena_bytes = 1'000'000;
    budget.max_leases = 64;
    appfw::HeavyBudgetTracker tracker(budget);

    capture_test::runtime::ManualClock clock;
    capture_test::runtime::CompletionQueue completions;
    capture_test::ui::UpdateScheduler scheduler;
    appfw::FakePermissionBackend permission_backend(completions, clock);
    permission_backend.set_state(appfw::Permission::Camera, appfw::PermissionState::Granted);
    appfw::PermissionService permissions(appfw::PermissionConfig{appfw::all_permissions_mask(), 16},
                                         permission_backend, completions, scheduler);
    (void)permissions.refresh();
    appfw::FramePool pool(8, 4096);
    auto device = std::make_unique<appfw::FakeCaptureDevice>(clock, completions);
    device->set_devices(capture_test::two_cameras());
    appfw::CapturePipelineConfig config;
    config.pool_capacity = 8;
    config.pool_max_frame_bytes = 4096;
    config.ring_capacity = 4;
    config.command_queue_depth = 4;
    appfw::CapturePipelineService pipeline(std::move(device), std::make_unique<appfw::CpuStage>(),
                                           pool, scheduler, completions, clock, &permissions,
                                           config, &tracker);
    appfw::CapturePressureHost host(pipeline, pool, budget);
    expect(host.adopt_tracker(tracker), "host adopts the tracker");
    pipeline.open("cam-back", 4, 3, 30);
    (void)host.step_once();
    (void)completions.run(64);
    (void)scheduler.flush();
    (void)host.step_once(); // warm the scratch/slot sizing

    // The measured window, like the capture suite's: metrics interval not elapsed and no
    // error state change, so no publish/error string is built. The one allocation the
    // budgeted path can still make is `set_error`'s string on a refusal - a cold path, not
    // the frame path - so the window first walks through any refusal state, then measures
    // clean steps only.
    // Measure clean steps at a fixed instant with the metrics interval not yet elapsed (the
    // capture suite's steady-state shape: a due publish posts through the CompletionQueue,
    // whose std::function may allocate - a documented drain cost, not a frame cost).
    clock.advance(config.metrics_min_interval_seconds);
    (void)host.step_once(); // one due publish, outside the window
    (void)completions.run(64);
    (void)scheduler.flush();
    clock.advance(0.0);
    const HeapWindow before = heap_window();
    for (int index = 0; index < 16; ++index) {
        (void)host.step_once();
    }
    const HeapWindow after = heap_window();
    expect(after.allocations == before.allocations && after.bytes == before.bytes,
           "budgeted step_once allocates nothing per frame in steady state");
}

} // namespace

void retention_hook_paths_allocate_nothing() {
    note_case("allocation: retention hooks allocate nothing with a hook registered");
    HeavyBudget budget;
    budget.cpu_arena_bytes = 100000;
    budget.max_leases = 100;
    appfw::HeavyBudgetTracker tracker(budget);
    // A fixed recorder that only stages the event value - the consumer shape the header
    // prescribes (never format on the producer thread).
    struct Recorder {
        std::uint64_t last_amount = 0;
        std::uint64_t movements = 0;
    };
    Recorder recorder;
    tracker.set_retention_hook(
        [](void* context, const appfw::HeavyBudgetTracker::RetentionEvent& event) noexcept {
            auto* self = static_cast<Recorder*>(context);
            self->last_amount = event.amount;
            ++self->movements;
        },
        &recorder);
    appfw::FramePool pool(2, 256);
    std::uint64_t pool_movements = 0;
    pool.set_retention_hook(
        [](void* context, const appfw::FramePool::RetentionEvent&) noexcept {
            ++(*static_cast<std::uint64_t*>(context));
        },
        &pool_movements);
    appfw::FrameMeta meta{};
    meta.sequence = 1;
    // Warm one full movement on each seam outside the window.
    expect(tracker.reserve(HeavyBudgetField::CpuArenaBytes, 32).has_value(), "warm reserve");
    expect(tracker.release(HeavyBudgetField::CpuArenaBytes, 32).has_value(), "warm release");
    auto warmed = pool.acquire(64, meta);
    expect(warmed.has_value(), "warm acquire");
    if (warmed.has_value()) {
        appfw::FrameLease warm_lease = std::move(*warmed);
        warm_lease.release();
    }

    const HeapWindow before = heap_window();
    for (int index = 0; index < 32; ++index) {
        const auto first = tracker.reserve(HeavyBudgetField::CpuArenaBytes, 128);
        expect(first.has_value(), "reserve under hook succeeds");
        const auto second = tracker.release(HeavyBudgetField::CpuArenaBytes, 128);
        expect(second.has_value(), "release under hook succeeds");
        auto acquired = pool.acquire(64, meta);
        expect(acquired.has_value(), "acquire under hook succeeds");
        if (acquired.has_value()) {
            appfw::FrameLease lease = std::move(*acquired);
            lease.release();
        }
    }
    const HeapWindow after = heap_window();
    expect(after.allocations == before.allocations && after.bytes == before.bytes,
           "retention reporting allocates nothing on the steady path");
    expect(recorder.movements >= 64, "tracker hook fired for every measured movement");
    expect(pool_movements >= 64, "pool hook fired for every measured movement");
    tracker.set_retention_hook(nullptr, nullptr);
    pool.set_retention_hook(nullptr, nullptr);
}

void run_heavy_memory_allocation_cases() {
    tracker_paths_allocate_nothing();
    registry_relieve_allocates_nothing();
    registry_resume_allocates_nothing();
    budgeted_step_allocates_nothing();
    retention_hook_paths_allocate_nothing();
}

} // namespace heavy_memory_test
