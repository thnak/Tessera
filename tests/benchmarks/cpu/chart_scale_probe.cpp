// SPDX-License-Identifier: MIT
//
// Chart scaling probe (Phase 1 P5 evidence gate): the two chart ingestion paths at growing series
// sizes, so each path's complexity class is visible in the numbers.
//   * Streaming: ChartSeriesRing append + decimation + SparklineRaster (spec: chart-series-v1.md).
//   * Options record: chart_with_appended / OptionsChartRaster::append_data + set_spec, then
//     update() (design: chart-update-api.md). Suspected O(N) per one-point append.
// Rows print exact allocation counters (replaced global operator new below, the
// alloc_per_frame_tests technique) and wall-clock medians (trend-only). Optional budget JSON
// (flat "row.unit_max": number) gates medians loosely. This file holds the streaming rows, the
// ring/sparkline fixtures and main(); chart_scale_options.cpp holds the options-path rows.

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif

#include "chart_scale_probe.hpp"
#include "tessera/detail/aligned_alloc.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/ui/chart/chart_decimate.hpp"
#include "tessera/ui/chart/chart_series.hpp"
#include "tessera/ui/chart/chart_update.hpp"
#include "tessera/ui/chart/options_chart.hpp"
#include "tessera/ui/chart/sparkline.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <new>
#include <string>
#include <utility>
#include <vector>

namespace chart_scale_probe {
bool g_counting = false;
std::size_t g_allocations = 0;
std::size_t g_bytes = 0;
double g_sink = 0.0;
std::uint64_t g_lcg_state = 0x243F6A8885A308D3ULL;
} // namespace chart_scale_probe

namespace {

using tessera::rendering::path::PathRasterizer;
using tessera::ui::chart::ChartSeriesRing;
namespace chart = tessera::ui::chart;
namespace path = tessera::rendering::path;

constexpr std::uint32_t kOptionsWidth = 800;
constexpr std::uint32_t kOptionsHeight = 300;
constexpr std::uint32_t kSparkWidth = 480;
constexpr std::uint32_t kSparkHeight = 120;

// Debug builds return it, Release builds never read it.
[[maybe_unused]] constexpr int kSkipExitCode = 77;

void count_allocation(std::size_t size) {
    if (chart_scale_probe::g_counting) {
        ++chart_scale_probe::g_allocations;
        chart_scale_probe::g_bytes += size;
    }
}

} // namespace

void* operator new(std::size_t size) {
    count_allocation(size);
    if (void* pointer = std::malloc(size == 0 ? 1 : size)) {
        return pointer;
    }
    throw std::bad_alloc();
}

void* operator new(std::size_t size, std::align_val_t alignment) {
    count_allocation(size);
    return tessera::detail::aligned_allocate(size, alignment);
}

void operator delete(void* pointer, std::align_val_t) noexcept {
    tessera::detail::aligned_release(pointer);
}

void operator delete(void* pointer, std::size_t, std::align_val_t) noexcept {
    tessera::detail::aligned_release(pointer);
}

void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    count_allocation(size);
    return std::malloc(size == 0 ? 1 : size);
}

void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
    count_allocation(size);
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

namespace chart_scale_probe {

ChartSeriesRing make_ring(std::size_t count) {
    reseed();
    ChartSeriesRing ring(count);
    for (std::size_t i = 0; i < count; ++i) {
        const bool ok =
            ring.append({static_cast<double>(i) * 0.1, static_cast<float>(next_value())});
        g_sink += ok ? 1.0 : 0.0;
    }
    return ring;
}

std::unique_ptr<PathRasterizer> make_rasterizer() {
    // The null backend on purpose: the ThorVG archive defines its own global operator new/delete
    // (tvgInitializer.cpp), which cannot link with this probe's counting replacement, and the
    // null backend still validates and counts every shape while the scene building under test runs
    // for real. See the CMake comment on this target.
    return path::make_path_rasterizer(path::PathBackend::null_backend);
}

// A flat JSON object of numbers: "key": number, ... Enough for a budget file, no parser library.
std::map<std::string, double> load_budget(const char* path) {
    std::map<std::string, double> budget;
#ifdef _WIN32
    FILE* file = nullptr; // fopen is C4996 (fatal) under MSVC; fopen_s is the checked form
    if (fopen_s(&file, path, "rb") != 0) {
        file = nullptr;
    }
#else
    FILE* file = std::fopen(path, "rb");
#endif
    if (file == nullptr) {
        return budget;
    }
    std::string text;
    char buffer[4096];
    std::size_t read = 0;
    while ((read = std::fread(buffer, 1, sizeof(buffer), file)) > 0) {
        text.append(buffer, read);
    }
    std::fclose(file);
    std::size_t at = 0;
    while (true) {
        const std::size_t key_begin = text.find('"', at);
        if (key_begin == std::string::npos) {
            break;
        }
        const std::size_t key_end = text.find('"', key_begin + 1);
        const std::size_t colon = key_end == std::string::npos ? key_end : text.find(':', key_end);
        if (key_end == std::string::npos || colon == std::string::npos) {
            break;
        }
        char* end = nullptr;
        const double value = std::strtod(text.c_str() + colon + 1, &end);
        if (end == text.c_str() + colon + 1) {
            at = key_end + 1;
            continue;
        }
        budget[text.substr(key_begin + 1, key_end - key_begin - 1)] = value;
        at = static_cast<std::size_t>(end - text.c_str());
    }
    return budget;
}

void print_rows(const std::vector<Row>& rows, const std::map<std::string, double>& budget,
                bool& ok) {
    for (const Row& row : rows) {
        std::printf("chart_scale_probe.%s.allocs=%llu\n", row.name.c_str(),
                    static_cast<unsigned long long>(row.allocations));
        std::printf("chart_scale_probe.%s.bytes=%llu\n", row.name.c_str(),
                    static_cast<unsigned long long>(row.bytes));
        std::printf("chart_scale_probe.%s.%s=%.3f\n", row.name.c_str(), row.unit_key, row.median);
        if (row.points >= 0) {
            std::printf("chart_scale_probe.%s.points=%lld\n", row.name.c_str(), row.points);
        }
        const std::string key = row.name + "." + row.unit_key + "_max";
        const auto found = budget.find(key);
        if (found != budget.end() && row.median > found->second) {
            std::fprintf(stderr, "chart_scale_probe: %s %.3f exceeds budget %.3f\n", key.c_str(),
                         row.median, found->second);
            ok = false;
        }
    }
    std::printf("\nchart_scale_probe: workload                          allocs      bytes   "
                "median\n");
    for (const Row& row : rows) {
        std::printf("chart_scale_probe: %-32s %6llu %10llu  %12.3f %s", row.name.c_str(),
                    static_cast<unsigned long long>(row.allocations),
                    static_cast<unsigned long long>(row.bytes), row.median, row.unit_label);
        if (row.points >= 0) {
            std::printf("  (%lld points)", row.points);
        }
        std::printf("\n");
    }
}

Row measure_ring_append(std::size_t count, int reps) {
    std::vector<double> durations;
    durations.reserve(static_cast<std::size_t>(reps));
    AllocCount total;
    for (int rep = 0; rep < reps; ++rep) {
        ChartSeriesRing ring(count); // the one construction allocation is not counted
        counting_begin();
        const double start = now_ns();
        for (std::size_t i = 0; i < count; ++i) {
            (void)ring.append({static_cast<double>(i) * 0.1, 1.0f});
        }
        const double elapsed = now_ns() - start;
        const AllocCount measured = counting_end();
        if (rep == 0) {
            total = measured;
        }
        durations.push_back(elapsed / static_cast<double>(count));
        g_sink += ring.newest().value + static_cast<double>(ring.size());
    }
    return {std::string("ring_append_") + std::to_string(count),
            total.allocations,
            total.bytes,
            median_of(std::move(durations)),
            "median_ns_per_append",
            "ns/append",
            -1};
}

Row measure_ring_decimate(const ChartSeriesRing& ring, std::size_t columns, int reps) {
    const double span = ring.newest().timestamp - ring.oldest().timestamp;
    const chart::ChartColumnMap map{ring.oldest().timestamp, static_cast<double>(columns) / span};
    std::vector<chart::DecimatedPoint> out(chart::decimated_capacity(columns));
    std::vector<double> durations;
    durations.reserve(static_cast<std::size_t>(reps));
    AllocCount total;
    long long points = -1;
    for (int rep = 0; rep < reps; ++rep) {
        counting_begin();
        const double start = now_ns();
        const std::size_t emitted =
            chart::decimate_min_max(ring, map, chart::SampleRange{0, ring.size()}, out);
        const double elapsed = now_ns() - start;
        const AllocCount measured = counting_end();
        if (rep == 0) {
            total = measured;
            points = static_cast<long long>(emitted);
        }
        durations.push_back(elapsed / static_cast<double>(ring.size()));
        g_sink += static_cast<double>(emitted) + (emitted > 0 ? out[0].value : 0.0);
    }
    return {std::string("ring_decimate_") + std::to_string(columns),
            total.allocations,
            total.bytes,
            median_of(std::move(durations)),
            "median_ns_per_sample",
            "ns/sample",
            points};
}

Row measure_sparkline_update(PathRasterizer& rasterizer, std::size_t count, int reps,
                             bool changed) {
    chart::SparklineConfig config;
    config.width = kSparkWidth;
    config.height = kSparkHeight;
    chart::SparklineRaster sparkline(rasterizer, config);
    ChartSeriesRing ring = make_ring(count);
    (void)sparkline.update(ring);
    double timestamp = ring.newest().timestamp;
    std::vector<double> durations;
    durations.reserve(static_cast<std::size_t>(reps));
    AllocCount total;
    long long points = -1;
    for (int rep = 0; rep < reps; ++rep) {
        if (changed) {
            timestamp += 0.1;
            (void)ring.append({timestamp, static_cast<float>(next_value())});
        }
        const std::uint64_t emitted_before = sparkline.stats().points_emitted;
        counting_begin();
        const double start = now_ns();
        const chart::ChartRasterUpdate update = sparkline.update(ring);
        const double elapsed = now_ns() - start;
        const AllocCount measured = counting_end();
        if (rep == 0) {
            total = measured;
            points = changed
                         ? static_cast<long long>(sparkline.stats().points_emitted - emitted_before)
                         : 0;
        }
        durations.push_back(elapsed / 1000.0);
        g_sink += update.changed ? 1.0 : 0.0;
    }
    const char* kind = changed ? "sparkline_update_" : "sparkline_nochange_";
    return {std::string(kind) + std::to_string(ring.size()),
            total.allocations,
            total.bytes,
            median_of(std::move(durations)),
            "median_us",
            "us",
            points};
}

} // namespace chart_scale_probe

namespace chart_scale_options {
using chart_scale_probe::RasterPhases;
using chart_scale_probe::Row;
using tessera::rendering::path::PathRasterizer;
using tessera::ui::chart::ChartSpec;

[[nodiscard]] ChartSpec make_bar_spec(std::size_t count);
void register_rows(std::vector<Row>& rows, PathRasterizer& rasterizer);
} // namespace chart_scale_options

// Release builds read the arguments, Debug builds skip before reaching them.
int main([[maybe_unused]] int argc, [[maybe_unused]] char** argv) {
#if !defined(NDEBUG)
    std::printf("chart_scale_probe: SKIP the timings are an uninstrumented Release claim\n");
    return kSkipExitCode;
#else
    std::map<std::string, double> budget;
    if (argc > 1) {
        budget = chart_scale_probe::load_budget(argv[1]);
        if (budget.empty()) {
            std::fprintf(stderr, "chart_scale_probe: cannot read the budget %s\n", argv[1]);
            return 2;
        }
    }
    auto rasterizer = chart_scale_probe::make_rasterizer();
    if (!rasterizer) {
        std::fprintf(stderr, "chart_scale_probe: no path rasterizer available\n");
        return 2;
    }
    std::printf("chart_scale_probe: rasterizer=%.*s (options %ux%u, sparkline %ux%u)\n",
                static_cast<int>(rasterizer->backend_name().size()),
                rasterizer->backend_name().data(), kOptionsWidth, kOptionsHeight, kSparkWidth,
                kSparkHeight);

    using namespace chart_scale_probe;
    std::vector<Row> rows;
    rows.push_back(measure_ring_append(1000, 101));
    rows.push_back(measure_ring_append(10000, 51));
    rows.push_back(measure_ring_append(100000, 21));

    const ChartSeriesRing big_ring = make_ring(100000);
    rows.push_back(measure_ring_decimate(big_ring, 128, 51));
    rows.push_back(measure_ring_decimate(big_ring, 512, 51));
    rows.push_back(measure_ring_decimate(big_ring, 2048, 51));

    chart_scale_options::register_rows(rows, *rasterizer);

    rows.push_back(measure_sparkline_update(*rasterizer, 1000, 51, true));
    rows.push_back(measure_sparkline_update(*rasterizer, 10000, 25, true));
    rows.push_back(measure_sparkline_update(*rasterizer, 10000, 101, false));

    std::printf("chart_scale_probe.checksum=%.3f\n", g_sink);
    bool ok = true;
    print_rows(rows, budget, ok);
    return ok ? 0 : 1;
#endif
}
