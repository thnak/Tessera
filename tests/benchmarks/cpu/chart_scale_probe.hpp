// SPDX-License-Identifier: MIT
//
// Shared declarations of chart_scale_probe (see the .cpp header comment for the workload). The
// counting globals are extern so the replaced global operator new (in chart_scale_probe.cpp)
// counts allocations made by the options-path measurement (chart_scale_options.cpp).
#pragma once

#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/ui/chart/chart_series.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace chart_scale_probe {

extern bool g_counting;
extern std::size_t g_allocations;
extern std::size_t g_bytes;
extern double g_sink;

struct AllocCount {
    std::size_t allocations = 0;
    std::size_t bytes = 0;
};

inline void counting_begin() {
    g_allocations = 0;
    g_bytes = 0;
    g_counting = true;
}

[[nodiscard]] inline AllocCount counting_snapshot() noexcept {
    return {g_allocations, g_bytes};
}

inline AllocCount counting_end() {
    g_counting = false;
    return counting_snapshot();
}

inline double now_ns() {
    return static_cast<double>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                   std::chrono::steady_clock::now().time_since_epoch())
                                   .count());
}

inline double median_of(std::vector<double> values) {
    if (values.empty()) {
        return 0.0;
    }
    const std::size_t mid = values.size() / 2;
    std::nth_element(values.begin(), values.begin() + static_cast<std::ptrdiff_t>(mid),
                     values.end());
    double result = values[mid];
    if (values.size() % 2 == 0) {
        const std::size_t below = mid;
        double lower = values[0];
        for (std::size_t i = 1; i < below; ++i) {
            lower = values[i] > lower ? values[i] : lower;
        }
        result = 0.5 * (lower + result);
    }
    return result;
}

// Deterministic values in [0, 100): an LCG, no wall clock and no system randomness.
extern std::uint64_t g_lcg_state;

inline double next_value() {
    g_lcg_state = g_lcg_state * 6364136223846793005ULL + 1442695040888963407ULL;
    return static_cast<double>((g_lcg_state >> 11U) & 0xFFFFU) / 655.35;
}

inline void reseed() {
    g_lcg_state = 0x243F6A8885A308D3ULL;
}

struct ChartSpec; // tessera::ui::chart::ChartSpec would drag the record in; see the .cpp files.

struct Row {
    std::string name;
    std::uint64_t allocations = 0;
    std::uint64_t bytes = 0;
    double median = 0.0;
    const char* unit_key = "median_us"; // machine-row suffix, e.g. median_ns_per_append
    const char* unit_label = "us";      // human suffix in the table
    long long points = -1;              // decimated/emitted points when the row keeps them
};

struct RasterPhases {
    Row combined;
    Row first_phase; // append_data/set_spec alone, before update()
};

void print_rows(const std::vector<Row>& rows, const std::map<std::string, double>& budget,
                bool& ok);
[[nodiscard]] std::map<std::string, double> load_budget(const char* path);

[[nodiscard]] tessera::ui::chart::ChartSeriesRing make_ring(std::size_t count);
[[nodiscard]] std::unique_ptr<tessera::rendering::path::PathRasterizer> make_rasterizer();

Row measure_ring_append(std::size_t count, int reps);
Row measure_ring_decimate(const tessera::ui::chart::ChartSeriesRing& ring, std::size_t columns,
                          int reps);
Row measure_sparkline_update(tessera::rendering::path::PathRasterizer& rasterizer,
                             std::size_t count, int reps, bool changed);

} // namespace chart_scale_probe
