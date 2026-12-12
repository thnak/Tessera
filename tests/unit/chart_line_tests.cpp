// SPDX-License-Identifier: MIT
//
// Decimation, the Line column-ring raster cache and the Sparkline (issue #184,
// docs/specs/chart-line-v1.md), on a fake rasterizer so the cache logic is tested everywhere. The
// ThorVG-backed pixels are checked by tests/gpu/chart_line_golden_tests.cpp.

#include "chart_line_support.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/ui/chart/chart_decimate.hpp"
#include "tessera/ui/chart/chart_raster_upload.hpp"
#include "tessera/ui/chart/chart_surface.hpp"
#include "tessera/ui/chart/line_chart.hpp"
#include "tessera/ui/chart/sparkline.hpp"

#include <algorithm>
#include <cstdint>
#include <exception>
#include <vector>

namespace {

using namespace tessera::test::chart_line;
namespace rhi = tessera::rendering::rhi;

bool decimation_bounds_and_extremes() {
    chart::ChartSeriesRing ring(20000);
    std::uint64_t index = 0;
    feed(ring, index, 10000, 0.001);            // 10 s, 1000 samples/s
    const chart::ChartColumnMap map{0.0, 40.0}; // 400 columns, 25 samples per column
    const chart::SampleRange all = chart::sample_range_for_columns(ring, map, 0, 399);
    std::vector<chart::DecimatedPoint> out(chart::decimated_capacity(400));
    const std::size_t written = chart::decimate_min_max(ring, map, all, out);
    bool ok = expect(written <= 2 * 400, "decimation emits at most two points per column") &&
              expect(written > 400, "a ripple series keeps both extremes in most columns");
    bool ordered = true;
    for (std::size_t i = 1; i < written; ++i) {
        ordered = ordered && out[i].x >= out[i - 1].x;
    }
    ok = expect(ordered, "decimated points are in time order") && ok;

    float raw_max = -1e9f;
    float raw_min = 1e9f;
    for (const auto& sample : ring) {
        raw_max = std::max(raw_max, sample.value);
        raw_min = std::min(raw_min, sample.value);
    }
    float dec_max = -1e9f;
    float dec_min = 1e9f;
    for (std::size_t i = 0; i < written; ++i) {
        dec_max = std::max(dec_max, out[i].value);
        dec_min = std::min(dec_min, out[i].value);
    }
    ok = expect(dec_max == raw_max && dec_min == raw_min, "decimation keeps the global extremes") &&
         ok;

    // Sparse data: a column with one sample emits one point; a gap column emits none.
    chart::ChartSeriesRing sparse(8);
    (void)sparse.append({0.5, 1.0f});
    (void)sparse.append({3.5, 2.0f});
    const chart::ChartColumnMap unit{0.0, 1.0};
    std::vector<chart::DecimatedPoint> small(chart::decimated_capacity(4));
    const std::size_t sparse_count = chart::decimate_min_max(
        sparse, unit, chart::sample_range_for_columns(sparse, unit, 0, 3), small);
    ok = expect(sparse_count == 2 && small[0].x == 0.5 && small[1].x == 3.5,
                "one sample per column emits one point, gaps emit none") &&
         ok;

    // A non-finite value is skipped, not propagated.
    chart::ChartSeriesRing bad(4);
    (void)bad.append({0.1, 1.0f});
    (void)bad.append({0.2, std::nanf("")});
    (void)bad.append({0.3, 3.0f});
    std::vector<chart::DecimatedPoint> three(chart::decimated_capacity(1));
    const std::size_t bad_count =
        chart::decimate_min_max(bad, unit, chart::SampleRange{0, 3}, three);
    ok = expect(bad_count == 2 && three[0].value == 1.0f && three[1].value == 3.0f,
                "non-finite values are skipped") &&
         ok;

    // The range widens by the whole neighbouring column so entering segments match a full draw.
    const chart::SampleRange middle = chart::sample_range_for_columns(ring, map, 100, 110);
    ok = expect(chart::lower_bound_column(ring, map, 100) >= middle.begin &&
                    middle.begin < chart::lower_bound_column(ring, map, 100) &&
                    middle.end > chart::lower_bound_column(ring, map, 111),
                "range includes the neighbouring columns") &&
         ok;
    return ok;
}

bool quads_helper() {
    const auto none = chart::make_chart_raster_quads(100, 0);
    const auto wrapped = chart::make_chart_raster_quads(100, 25);
    return expect(none.count == 1 && none.quads[0].u0 == 0.0f && none.quads[0].u1 == 1.0f,
                  "unscrolled raster is one quad") &&
           expect(wrapped.count == 2 && wrapped.quads[0].dst_width == 75.0f &&
                      wrapped.quads[0].u0 == 0.25f && wrapped.quads[1].dst_x == 75.0f &&
                      wrapped.quads[1].u1 == 0.25f,
                  "a scrolled raster is two quads split at the wrap");
}

chart::LineChartConfig line_config() {
    chart::LineChartConfig c;
    c.width = 64;
    c.height = 32;
    c.pixels_per_second = 8.0;
    return c;
}

bool line_validation_and_budget() {
    ColumnRasterizer fake;
    bool ok = true;
    const auto throws = [&](chart::LineChartConfig c) {
        try {
            chart::LineChartRaster raster(fake, c);
        } catch (const std::invalid_argument&) {
            return true;
        }
        return false;
    };
    chart::LineChartConfig c = line_config();
    c.width = 0;
    ok = expect(throws(c), "zero width is refused") && ok;
    c = line_config();
    c.width = chart::kMaxChartRasterWidth + 1;
    ok = expect(throws(c), "over-wide raster is refused") && ok;
    c = line_config();
    c.width = 8000;
    c.height = 4000; // 128 MB of RGBA8
    ok = expect(throws(c), "a raster over the byte budget is refused") && ok;
    c = line_config();
    c.value_max = c.value_min;
    ok = expect(throws(c), "an empty value domain is refused") && ok;
    c = line_config();
    c.pixels_per_second = 0.0;
    ok = expect(throws(c), "a zero scale is refused") && ok;

    chart::LineChartRaster raster(fake, line_config());
    const std::uint64_t budget = chart::LineChartRaster::budget_bytes(line_config());
    // 64x32 pixels, one 72-column scratch chunk, and a point buffer far smaller than either.
    constexpr std::uint64_t kImages = (64ULL + 72ULL) * 32ULL * 4ULL;
    ok = expect(raster.memory_bytes() == budget && budget >= kImages && budget < kImages + 8192ULL,
                "memory budget is the pixels, one scratch chunk and a bounded point buffer") &&
         ok;
    const std::uint64_t large = chart::LineChartRaster::budget_bytes([] {
        chart::LineChartConfig big;
        big.width = 1920;
        big.height = 400;
        return big;
    }());
    ok = expect(large < 4ULL * 1024ULL * 1024ULL, "a 1920x400 streaming chart stays under 4 MiB") &&
         ok;
    ok = expect(!raster.set_value_range(1.0f, 1.0f), "an empty range is rejected") && ok;
    return ok;
}

// The core property: after any number of appends, the incrementally updated raster is
// byte-identical to a raster drawn from scratch from the same ring, across fill, scroll and
// column-ring wrap.
bool incremental_equals_full() {
    ColumnRasterizer fake;
    ColumnRasterizer fresh_fake;
    chart::ChartSeriesRing ring(4096);
    chart::LineChartRaster live(fake, line_config());
    std::uint64_t index = 0;
    bool ok = true;
    bool saw_wrap = false;
    bool saw_two_bands = false;
    std::uint64_t full_before = 0;
    for (int step = 0; step < 700 && ok; ++step) {
        // Mix of bursts and single appends, including appends that stay in one column.
        feed(ring, index, step % 7 == 0 ? 11 : 1, step % 3 == 0 ? 0.0625 : 0.02);
        const chart::ChartRasterUpdate update = live.update(ring);
        saw_wrap = saw_wrap || live.wrap() != 0;
        saw_two_bands = saw_two_bands || update.band_count == 2;
        chart::LineChartRaster fresh(fresh_fake, line_config());
        (void)fresh.update(ring);
        const auto a = live.pixels();
        const auto b = fresh.pixels();
        ok = expect(std::equal(a.begin(), a.end(), b.begin(), b.end()),
                    "incremental raster equals a fresh full raster");
        if (step == 0) {
            full_before = live.stats().full_rasters;
        }
    }
    ok = expect(saw_wrap, "the window scrolled past the column ring's wrap") && ok;
    ok = expect(saw_two_bands, "a band crossing the wrap is reported as two bands") && ok;
    ok = expect(live.stats().full_rasters == full_before,
                "streaming appends after the first draw never redraw every column") &&
         ok;
    return ok;
}

chart::LineChartConfig area_config() {
    chart::LineChartConfig c = line_config();
    c.fill = path::Rgba8{40, 90, 200, 64};
    return c;
}

std::size_t painted_pixels(std::span<const std::uint8_t> pixels) {
    std::size_t count = 0;
    for (std::size_t i = 3; i < pixels.size(); i += 4) {
        count += pixels[i] != 0 ? 1U : 0U;
    }
    return count;
}

bool area_fills_under_the_line_and_stays_incremental() {
    ColumnRasterizer fake;
    ColumnRasterizer fresh_fake;
    ColumnRasterizer stroke_fake;
    chart::ChartSeriesRing ring(4096);
    chart::LineChartRaster live(fake, area_config());
    std::uint64_t index = 0;
    bool ok = true;
    for (int step = 0; step < 300 && ok; ++step) {
        feed(ring, index, step % 7 == 0 ? 11 : 1, step % 3 == 0 ? 0.0625 : 0.02);
        (void)live.update(ring);
        chart::LineChartRaster fresh(fresh_fake, area_config());
        (void)fresh.update(ring);
        const auto a = live.pixels();
        const auto b = fresh.pixels();
        ok = expect(std::equal(a.begin(), a.end(), b.begin(), b.end()),
                    "an incremental area raster equals a fresh full area raster");
    }
    chart::LineChartRaster stroke_only(stroke_fake, line_config());
    (void)stroke_only.update(ring);
    ok = expect(painted_pixels(live.pixels()) > 2 * painted_pixels(stroke_only.pixels()),
                "the area paints far more than the stroke alone") &&
         ok;
    // The bottom row of a column under the line carries the fill, the top row (above) stays clear.
    const auto pixels = live.pixels();
    const std::uint32_t column = 40;
    const std::size_t bottom = (static_cast<std::size_t>(31) * 64 + column) * 4;
    ok = expect(pixels[bottom] == 40 && pixels[bottom + 3] == 64,
                "the bottom of the plot holds the fill colour") &&
         ok;
    ok = expect(live.memory_bytes() > chart::LineChartRaster::budget_bytes(line_config()),
                "the fill's polygon is part of the memory budget") &&
         ok;
    return ok;
}

// Issue #1706: the pinned domain is a float range end to end. A sub-integer domain
// (0.25..0.75, an ML fitness score) validates, rejected domains stay rejected, and the drawn
// raster is the fresh-draw raster (the y map is the only input the domain changes).
bool float_domain() {
    ColumnRasterizer fake;
    ColumnRasterizer fresh_fake;
    chart::LineChartConfig c = line_config();
    c.value_min = 0.25f;
    c.value_max = 0.75f;
    chart::LineChartRaster live(fake, c);
    chart::ChartSeriesRing ring(64);
    std::uint64_t index = 0;
    feed(ring, index, 200, 0.02);
    (void)live.update(ring);
    chart::LineChartRaster fresh(fresh_fake, c);
    (void)fresh.update(ring);
    bool ok = expect(std::equal(live.pixels().begin(), live.pixels().end(), fresh.pixels().begin()),
                     "a float domain draws like a fresh draw");
    ok = expect(painted_pixels(live.pixels()) > 0, "a float domain paints the series") && ok;
    ok = expect(live.set_value_range(0.1f, 0.9f), "a float range re-pins") && ok;
    ok = expect(!live.set_value_range(0.75f, 0.25f), "a reversed float range is rejected") && ok;
    ok = expect(!live.set_value_range(std::nanf(""), 1.0f), "a non-finite bound is rejected") && ok;
    // The integer domain the TSX defaults spell (0..100) is the same float range.
    chart::LineChartConfig whole = line_config();
    whole.value_min = 0.0f;
    whole.value_max = 100.0f;
    chart::LineChartRaster whole_raster(fake, whole);
    ok = expect(whole_raster.set_value_range(0.25f, 0.75f),
                "an int-spelled range re-pins to floats") &&
         ok;
    return ok;
}

bool area_surface_defaults_and_uploads() {
    auto device = tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    ColumnRasterizer fake;
    auto surface = chart::ChartSurface::make_area(*device, fake, line_config(), 4096, "CPU");
    std::uint64_t index = 0;
    feed(surface->series(), index, 40, 0.0625);
    const chart::ChartSurfaceUpdate update = surface->update();
    return expect(update.changed && !update.failed && update.bytes > 0,
                  "an area surface uploads like a line surface") &&
           expect(fake.calls > 0, "the rasterizer ran");
}

bool band_width_is_bounded() {
    ColumnRasterizer fake;
    chart::ChartSeriesRing ring(4096);
    chart::LineChartRaster live(fake, line_config());
    std::uint64_t index = 0;
    feed(ring, index, 800, 0.0625);
    (void)live.update(ring);
    const std::uint64_t before = live.stats().columns_rasterized;
    feed(ring, index, 1, 0.0625);
    const chart::ChartRasterUpdate update = live.update(ring);
    const std::uint64_t band = live.stats().columns_rasterized - before;
    // One new sample: the previous newest column minus the stroke reach, up to the new column.
    return expect(update.changed && !update.full && band <= 8 && band < 64,
                  "one appended sample redraws a few columns, not the plot") &&
           expect(live.update(ring).changed == false, "an unchanged ring costs nothing") &&
           expect(live.stats().band_rasters >= 1, "bands were rasterized");
}

bool invalidation_and_truncation() {
    ColumnRasterizer fake;
    chart::ChartSeriesRing ring(4096);
    chart::LineChartRaster live(fake, line_config());
    std::uint64_t index = 0;
    feed(ring, index, 300, 0.0625);
    (void)live.update(ring);
    feed(ring, index, 1, 0.0625);
    const std::uint64_t fulls = live.stats().full_rasters;
    bool ok = expect(live.set_value_range(0.0f, 2.0f), "a valid range is accepted");
    const chart::ChartRasterUpdate update = live.update(ring);
    ok = expect(update.full && live.stats().full_rasters == fulls + 1,
                "changing the y domain redraws everything") &&
         ok;
    ok = expect(!live.update(ring).changed, "a completed redraw clears the invalidation") && ok;

    // A ring far smaller than the window drops visible samples: full redraw, still correct.
    ColumnRasterizer small_fake;
    ColumnRasterizer fresh_fake;
    chart::ChartSeriesRing small(12);
    chart::LineChartRaster truncated(small_fake, line_config());
    std::uint64_t k = 0;
    for (int i = 0; i < 400; ++i) {
        feed(small, k, 1, 0.0625);
        (void)truncated.update(small);
    }
    chart::LineChartRaster fresh(fresh_fake, line_config());
    (void)fresh.update(small);
    const auto a = truncated.pixels();
    const auto b = fresh.pixels();
    ok = expect(truncated.stats().truncation_rasters > 0, "dropped visible samples are detected") &&
         ok;
    ok = expect(std::equal(a.begin(), a.end(), b.begin(), b.end()),
                "a truncating ring still equals a fresh draw") &&
         ok;

    // Clearing the ring blanks the raster; a restart far in the future draws from scratch.
    ring.clear();
    const chart::ChartRasterUpdate cleared = live.update(ring);
    ok = expect(cleared.full && cleared.changed, "an emptied ring blanks the raster") && ok;
    bool blank = true;
    for (const std::uint8_t byte : live.pixels()) {
        blank = blank && byte == 0;
    }
    ok = expect(blank, "the blanked raster is the background") && ok;
    return ok;
}

bool sparkline_behaviour() {
    ColumnRasterizer fake;
    chart::SparklineConfig config;
    config.width = 80;
    config.height = 24;
    chart::SparklineRaster spark(fake, config);
    chart::ChartSeriesRing ring(500);
    bool ok = expect(!spark.update(ring).changed && fake.calls == 0, "an empty ring draws nothing");
    std::uint64_t index = 0;
    feed(ring, index, 1, 0.01);
    ok = expect(spark.update(ring).changed && fake.calls == 1, "one sample draws a dot") && ok;
    feed(ring, index, 399, 0.01);
    ok = expect(spark.update(ring).full && fake.calls == 2, "a changed ring redraws") && ok;
    ok = expect(!spark.update(ring).changed && fake.calls == 2,
                "an unchanged ring costs a comparison, not a raster") &&
         ok;
    feed(ring, index, 300, 0.01); // wraps the 500-sample ring
    ok = expect(spark.update(ring).changed && fake.calls == 3, "a wrapped ring redraws") && ok;
    ok = expect(spark.stats().points_emitted <= 3 * 2 * 82,
                "the sparkline hands the rasterizer at most two points per column") &&
         ok;
    const std::uint64_t budget = chart::SparklineRaster::budget_bytes(config);
    ok = expect(spark.memory_bytes() == budget && budget < 80ULL * 24ULL * 4ULL + 8192ULL,
                "sparkline budget is its pixels plus a small point buffer") &&
         ok;
    config.padding = 40.0f;
    try {
        chart::SparklineRaster bad(fake, config);
        ok = expect(false, "a padding that leaves no plot is refused") && ok;
    } catch (const std::invalid_argument&) {
    }
    return ok;
}

bool uploads_only_dirty_bands() {
    auto device = tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    ColumnRasterizer fake;
    chart::ChartSeriesRing ring(4096);
    chart::LineChartRaster live(fake, line_config());
    auto texture = device->create_texture(rhi::TextureDesc{{live.width(), live.height()}});
    std::uint64_t index = 0;
    feed(ring, index, 200, 0.0625);
    const auto update = live.update(ring);
    try {
        chart::upload_chart_raster(*texture, live.pixels().data(), live.width(), live.height(),
                                   update);
        feed(ring, index, 1, 0.0625);
        chart::upload_chart_raster(*texture, live.pixels().data(), live.width(), live.height(),
                                   live.update(ring));
    } catch (const std::exception& error) {
        return expect(false, error.what());
    }
    return expect(update.full && update.band_count == 1 && update.bands[0].width == 64,
                  "the first update reports one full-width band");
}

} // namespace

int run_chart_line_allocation_tests();

int main() {
    bool ok = decimation_bounds_and_extremes();
    ok = quads_helper() && ok;
    ok = line_validation_and_budget() && ok;
    ok = float_domain() && ok;
    ok = incremental_equals_full() && ok;
    ok = area_fills_under_the_line_and_stays_incremental() && ok;
    ok = area_surface_defaults_and_uploads() && ok;
    ok = band_width_is_bounded() && ok;
    ok = invalidation_and_truncation() && ok;
    ok = sparkline_behaviour() && ok;
    ok = uploads_only_dirty_bands() && ok;
    if (run_chart_line_allocation_tests() != 0) {
        ok = false;
    }
    return ok ? 0 : 1;
}
