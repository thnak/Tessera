// SPDX-License-Identifier: MIT
//
// The options-path rows of chart_scale_probe (see chart_scale_probe.cpp): validation, the pure
// record append, and the two-phase raster change (append_data/set_spec, then update()). The
// raster holds a full-size image, so each rep builds a fresh settled raster outside the counted
// region and the measured change is the production public API, animations off and snap.

#include "chart_scale_probe.hpp"
#include "tessera/ui/chart/chart_options.hpp"
#include "tessera/ui/chart/chart_update.hpp"
#include "tessera/ui/chart/options_chart.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace chart_scale_options {
namespace {

using chart_scale_probe::AllocCount;
using chart_scale_probe::RasterPhases;
using chart_scale_probe::Row;
using tessera::rendering::path::PathRasterizer;
using tessera::ui::chart::ChartAppend;
using tessera::ui::chart::ChartSpec;
namespace chart = tessera::ui::chart;

constexpr std::uint32_t kOptionsWidth = 800;
constexpr std::uint32_t kOptionsHeight = 300;

[[nodiscard]] std::unique_ptr<chart::OptionsChartRaster>
make_options_raster(PathRasterizer& rasterizer, const ChartSpec& spec) {
    chart::OptionsChartConfig config;
    config.width = kOptionsWidth;
    config.height = kOptionsHeight;
    config.spec = spec;
    auto raster = std::make_unique<chart::OptionsChartRaster>(rasterizer, config);
    (void)raster->update(); // settle the initial draw outside the measured phases
    return raster;
}

std::size_t spec_points(const ChartSpec& spec) {
    return spec.series[0].data.size();
}

Row us_row(std::string name, AllocCount total, std::vector<double> durations) {
    return {std::move(name),
            total.allocations,
            total.bytes,
            chart_scale_probe::median_of(std::move(durations)),
            "median_us",
            "us",
            -1};
}

// One counted, timed call: elapsed µs, with the counter left in counting_snapshot().
template<typename F> double timed_counted(F&& fn) {
    chart_scale_probe::counting_begin();
    const double start = chart_scale_probe::now_ns();
    fn();
    const double micros = (chart_scale_probe::now_ns() - start) / 1000.0;
    chart_scale_probe::g_counting = false;
    return micros;
}

Row measure_validate(const ChartSpec& spec, int reps) {
    std::vector<double> durations;
    AllocCount total;
    for (int rep = 0; rep < reps; ++rep) {
        const double micros = timed_counted([&] {
            const std::vector<chart::ChartDiagnostic> diagnostics =
                chart::validate_chart_options(spec);
            chart_scale_probe::g_sink += static_cast<double>(diagnostics.size());
        });
        if (rep == 0) {
            total = chart_scale_probe::counting_snapshot();
        }
        durations.push_back(micros);
    }
    return us_row("options_validate_" + std::to_string(spec_points(spec)), total,
                  std::move(durations));
}

Row measure_pure_append(const ChartSpec& spec, int reps) {
    ChartAppend append;
    append.series = 0;
    append.values = {42.0};
    std::vector<double> durations;
    AllocCount total;
    for (int rep = 0; rep < reps; ++rep) {
        const double micros = timed_counted([&] {
            const std::optional<ChartSpec> next = chart::chart_with_appended(spec, append);
            chart_scale_probe::g_sink +=
                next.has_value() ? static_cast<double>(next->series[0].data.size()) : 0.0;
        });
        if (rep == 0) {
            total = chart_scale_probe::counting_snapshot();
        }
        durations.push_back(micros);
    }
    return us_row("options_append_pure_" + std::to_string(spec_points(spec)), total,
                  std::move(durations));
}

// Fresh raster per rep (settled outside the counted region), then the counted two-phase change:
// apply() is timed and snapshotted, update() completes the combined row.
template<typename Apply>
RasterPhases measure_raster_change(PathRasterizer& rasterizer, const ChartSpec& spec, int reps,
                                   const char* combined_prefix, const char* phase_prefix,
                                   Apply&& apply) {
    std::vector<double> phase_durations;
    std::vector<double> combined_durations;
    AllocCount phase_total;
    AllocCount combined_total;
    for (int rep = 0; rep < reps; ++rep) {
        auto raster = make_options_raster(rasterizer, spec);
        chart_scale_probe::counting_begin();
        const double start = chart_scale_probe::now_ns();
        const bool ok = apply(*raster, rep);
        const double after_phase = chart_scale_probe::now_ns();
        const AllocCount phase = chart_scale_probe::counting_snapshot();
        const chart::ChartRasterUpdate update = raster->update();
        const double done = chart_scale_probe::now_ns();
        const AllocCount combined = chart_scale_probe::counting_end();
        if (rep == 0) {
            phase_total = phase;
            combined_total = combined;
        }
        phase_durations.push_back((after_phase - start) / 1000.0);
        combined_durations.push_back((done - start) / 1000.0);
        chart_scale_probe::g_sink += (ok ? 1.0 : 0.0) + (update.changed ? 1.0 : 0.0) +
                                     static_cast<double>(raster->spec().series[0].data.size());
    }
    const std::string suffix = std::to_string(spec_points(spec));
    return {us_row(std::string(combined_prefix) + suffix, combined_total,
                   std::move(combined_durations)),
            us_row(std::string(phase_prefix) + suffix, phase_total, std::move(phase_durations))};
}

RasterPhases measure_raster_append(PathRasterizer& rasterizer, const ChartSpec& spec, int reps) {
    ChartAppend append;
    append.series = 0;
    append.values = {42.0};
    return measure_raster_change(
        rasterizer, spec, reps, "options_append_1_", "options_append_data_",
        [&](chart::OptionsChartRaster& raster, int) { return raster.append_data(append, false); });
}

RasterPhases measure_raster_set_spec(PathRasterizer& rasterizer, const ChartSpec& spec, int reps) {
    return measure_raster_change(rasterizer, spec, reps, "options_update_full_",
                                 "options_set_spec_",
                                 [&](chart::OptionsChartRaster& raster, int rep) {
                                     ChartSpec next = spec;
                                     next.series[0].data.back() = 42.0 + static_cast<double>(rep);
                                     return raster.set_spec(next);
                                 });
}

Row measure_build_scene(const ChartSpec& spec, int reps) {
    std::vector<double> durations;
    AllocCount total;
    for (int rep = 0; rep < reps; ++rep) {
        const double micros = timed_counted([&] {
            const chart::OptionsChartScene scene =
                chart::build_options_chart_scene(spec, kOptionsWidth, kOptionsHeight);
            chart_scale_probe::g_sink +=
                static_cast<double>(scene.shapes.size() + scene.bars.size());
        });
        if (rep == 0) {
            total = chart_scale_probe::counting_snapshot();
        }
        durations.push_back(micros);
    }
    return us_row("options_build_scene_" + std::to_string(spec_points(spec)), total,
                  std::move(durations));
}

void append_phases(std::vector<Row>& rows, RasterPhases phases) {
    rows.push_back(std::move(phases.combined));
    rows.push_back(std::move(phases.first_phase));
}

} // namespace

ChartSpec make_bar_spec(std::size_t count) {
    chart_scale_probe::reseed();
    ChartSpec spec;
    spec.type = chart::ChartType::Bar;
    chart::ChartSeriesSpec series;
    series.name = "S";
    series.data.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        series.data.push_back(chart_scale_probe::next_value());
    }
    spec.series.push_back(std::move(series));
    return spec;
}

void register_rows(std::vector<Row>& rows, PathRasterizer& rasterizer) {
    const ChartSpec spec_1k = make_bar_spec(1000);
    const ChartSpec spec_10k = make_bar_spec(10000);
    rows.push_back(measure_validate(spec_1k, 51));
    rows.push_back(measure_validate(spec_10k, 51));
    rows.push_back(measure_pure_append(spec_1k, 51));
    rows.push_back(measure_pure_append(spec_10k, 21));
    append_phases(rows, measure_raster_append(rasterizer, spec_1k, 21));
    append_phases(rows, measure_raster_append(rasterizer, spec_10k, 11));
    append_phases(rows, measure_raster_set_spec(rasterizer, spec_1k, 21));
    append_phases(rows, measure_raster_set_spec(rasterizer, spec_10k, 11));
    rows.push_back(measure_build_scene(spec_1k, 21));
    rows.push_back(measure_build_scene(spec_10k, 11));
}

} // namespace chart_scale_options
