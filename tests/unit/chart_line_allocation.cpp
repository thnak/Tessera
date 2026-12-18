// SPDX-License-Identifier: MIT
//
// Zero-allocation proof for the path-drawn chart components (issue #184,
// docs/specs/chart-line-v1.md section 6): the chart_node_allocation technique (global operator
// new/delete replaced, every allocation in this binary counted). The rasterizer is a no-op fake, so
// the window measures the chart's own code: decimation, polyline build, band bookkeeping. The real
// rasterizer's allocations are a separate budget and are reported by the golden test, not asserted.
//
// GCC at -O3 inlines the replaced operator new/delete pair into std::make_unique and then flags the
// free() inside our operator delete; the pair is intentionally malloc/free.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif

#include "chart_line_support.hpp"
#include "tessera/detail/aligned_alloc.hpp"
#include "tessera/ui/chart/line_chart.hpp"
#include "tessera/ui/chart/sparkline.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>

namespace {

std::size_t g_allocation_count = 0;
std::size_t g_allocated_bytes = 0;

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

void operator delete(void* memory) noexcept {
    std::free(memory);
}

void operator delete[](void* memory) noexcept {
    std::free(memory);
}

void operator delete(void* memory, std::size_t) noexcept {
    std::free(memory);
}

void operator delete[](void* memory, std::size_t) noexcept {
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

namespace {

using namespace tessera::test::chart_line;

bool line_chart_steady_state_allocates_nothing() {
    NoopRasterizer rasterizer;
    chart::ChartSeriesRing ring(2048);
    chart::LineChartConfig config;
    config.width = 256;
    config.height = 64;
    config.pixels_per_second = 32.0;
    chart::LineChartRaster live(rasterizer, config);
    std::uint64_t index = 0;
    // Warm up past a full ring wrap and several column-ring wraps: the steady state.
    for (int i = 0; i < 4000; ++i) {
        feed(ring, index, 1, 0.01);
        (void)live.update(ring);
    }
    const std::size_t count = g_allocation_count;
    const std::size_t bytes = g_allocated_bytes;
    for (int i = 0; i < 4000; ++i) {
        feed(ring, index, i % 5 == 0 ? 4 : 1, 0.01);
        (void)live.update(ring);
        (void)live.quads();
    }
    const bool ok = expect(g_allocation_count == count && g_allocated_bytes == bytes,
                           "line chart append/update allocates nothing in steady state") &&
                    expect(live.stats().band_rasters > 4000 && rasterizer.calls > 4000,
                           "the measured window really rasterized bands");
    return ok;
}

bool sparkline_steady_state_allocates_nothing() {
    NoopRasterizer rasterizer;
    chart::ChartSeriesRing ring(600);
    chart::SparklineConfig config;
    config.width = 120;
    config.height = 32;
    chart::SparklineRaster spark(rasterizer, config);
    std::uint64_t index = 0;
    for (int i = 0; i < 1500; ++i) {
        feed(ring, index, 1, 0.01);
        (void)spark.update(ring);
    }
    const std::size_t count = g_allocation_count;
    const std::size_t bytes = g_allocated_bytes;
    for (int i = 0; i < 2000; ++i) {
        feed(ring, index, 1, 0.01);
        (void)spark.update(ring);
    }
    return expect(g_allocation_count == count && g_allocated_bytes == bytes,
                  "sparkline update allocates nothing in steady state") &&
           expect(spark.stats().rasters > 3000, "the measured window really rasterized");
}

bool construction_is_the_only_allocation() {
    NoopRasterizer rasterizer;
    chart::LineChartConfig config;
    config.width = 640;
    config.height = 200;
    const std::size_t before = g_allocated_bytes;
    chart::LineChartRaster live(rasterizer, config);
    const std::size_t used = g_allocated_bytes - before;
    const std::uint64_t budget = chart::LineChartRaster::budget_bytes(config);
    return expect(used >= budget && used <= budget + 256,
                  "construction allocates the documented budget and nothing else");
}

} // namespace

int run_chart_line_allocation_tests() {
    bool ok = line_chart_steady_state_allocates_nothing();
    ok = sparkline_steady_state_allocates_nothing() && ok;
    ok = construction_is_the_only_allocation() && ok;
    return ok ? 0 : 1;
}
