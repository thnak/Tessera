// SPDX-License-Identifier: MIT
//
// Steady-state allocation proof for the capture pipeline (design 4.3/4.5: "nothing allocates
// per frame"). Replaces the global operator new/delete exactly like
// appfw_observable_allocation.cpp, so every allocation in this binary is counted and a
// measured window that reports no change really did not allocate.
//
// The contract under test: after open (which sizes the pool scratch and the command vector),
// repeated step_once() calls at a fixed ManualClock instant allocate nothing - no per-frame
// pool growth, no per-frame command vector, no metrics snapshot copy on the heap. Publishes
// post through the CompletionQueue, whose std::function post may allocate; that is the queue's
// documented cost (a drain, not a frame), so the window measures steps whose metrics interval
// has not elapsed (no publish) - the steady frame path itself.

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif

#include "capture_test_support.hpp"
#include "tessera/detail/aligned_alloc.hpp"

#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <new>

namespace {

// Atomics: the global operator new/delete are shared by every thread in the binary (the capture
// suite's threaded path starts threads before this TU's measured window), so the counting
// replacement must not race on plain counters under TSan (issue #1891).
std::atomic<std::size_t> g_allocation_count{0};
std::atomic<std::size_t> g_allocated_bytes{0};

struct HeapWindow {
    std::size_t allocations = 0;
    std::size_t bytes = 0;
};

[[nodiscard]] HeapWindow heap_window() noexcept {
    return HeapWindow{g_allocation_count.load(std::memory_order_relaxed),
                      g_allocated_bytes.load(std::memory_order_relaxed)};
}

} // namespace

void* operator new(std::size_t size) {
    g_allocation_count.fetch_add(1, std::memory_order_relaxed);
    g_allocated_bytes.fetch_add(size, std::memory_order_relaxed);
    if (void* const memory = std::malloc(size == 0 ? 1 : size)) {
        return memory;
    }
    throw std::bad_alloc();
}

void* operator new(std::size_t size, std::align_val_t alignment) {
    g_allocation_count.fetch_add(1, std::memory_order_relaxed);
    g_allocated_bytes.fetch_add(size, std::memory_order_relaxed);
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

namespace capture_test {

namespace {

void steady_state_allocates_nothing() {
    note_case("allocation: step_once allocates nothing in steady state");
    // The fixture and its pipeline already exist (open sized the pool, scratch and command
    // vector). Constructing it allocated; the measured window starts after open_ready.
    Fixture fixture;
    fixture.open_ready("cam-back");
    // Warm the one-time scratch sizing (pool slot bytes) before measuring.
    (void)fixture.step(1);
    const HeapWindow before = heap_window();
    for (int index = 0; index < 16; ++index) {
        (void)fixture.svc().step_once();
    }
    const HeapWindow after = heap_window();
    expect(after.allocations == before.allocations && after.bytes == before.bytes,
           "step_once allocates nothing per frame in steady state");
}

} // namespace

bool capture_steady_state_allocates_nothing() {
    steady_state_allocates_nothing();
    return failures == 0;
}

} // namespace capture_test
