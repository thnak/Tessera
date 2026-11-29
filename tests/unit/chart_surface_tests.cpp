// SPDX-License-Identifier: MIT
//
// ChartSurface (issue #1082, docs/specs/chart-line-v1.md section 9): band uploads, invalidation,
// device-loss recreation, failure retry and the accessibility text, on the null device with the
// deterministic column rasterizer.

#include "chart_line_support.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/ui/chart/chart_surface.hpp"

#include <algorithm>
#include <string>

namespace {

using namespace tessera::test::chart_line;
namespace rhi = tessera::rendering::rhi;

chart::LineChartConfig line_config() {
    chart::LineChartConfig c;
    c.width = 64;
    c.height = 32;
    c.pixels_per_second = 8.0;
    return c;
}

chart::SparklineConfig spark_config() {
    chart::SparklineConfig c;
    c.width = 40;
    c.height = 16;
    return c;
}

std::unique_ptr<rhi::Device> null_device() {
    return tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
}

class FailingRasterizer final : public path::PathRasterizer {
public:
    [[nodiscard]] std::string_view backend_name() const noexcept override {
        return "failing";
    }
    [[nodiscard]] std::expected<path::RasterStats, path::RasterError>
    rasterize(std::span<const path::PathShape> shapes, const path::RasterTarget&) override {
        if (fail) {
            return std::unexpected(path::RasterError::invalid_target);
        }
        return path::RasterStats{static_cast<std::uint32_t>(shapes.size())};
    }
    bool fail = true;
};

bool line_uploads_only_bands() {
    auto device = null_device();
    ColumnRasterizer fake;
    auto surface = chart::ChartSurface::make_line(*device, fake, line_config(), 4096, "cpu");
    bool ok = expect(surface->texture() != nullptr, "the surface owns a texture");
    std::uint64_t index = 0;
    feed(surface->series(), index, 200, 0.0625);
    const auto first = surface->update();
    ok = expect(first.changed && first.full && first.bands == 1 && !first.failed,
                "the first update uploads one full image") &&
         ok;
    ok = expect(first.bytes == 64ULL * 32ULL * 4ULL, "a full upload is the whole image") && ok;
    feed(surface->series(), index, 1, 0.0625);
    const auto next = surface->update();
    ok = expect(next.changed && !next.full && next.bytes > 0 && next.bytes < first.bytes / 4,
                "one appended sample uploads a narrow band") &&
         ok;
    const auto idle = surface->update();
    ok = expect(!idle.changed && idle.bands == 0 && idle.bytes == 0,
                "an unchanged series uploads nothing") &&
         ok;
    ok = expect(surface->stats().uploads == first.bands + next.bands &&
                    surface->stats().bytes_uploaded == first.bytes + next.bytes &&
                    surface->stats().full_uploads == 1,
                "stats add up") &&
         ok;
    return ok;
}

bool invalidate_and_device_loss() {
    auto device = null_device();
    ColumnRasterizer fake;
    auto surface = chart::ChartSurface::make_line(*device, fake, line_config(), 4096);
    std::uint64_t index = 0;
    feed(surface->series(), index, 100, 0.0625);
    (void)surface->update();
    surface->invalidate();
    const auto again = surface->update();
    bool ok = expect(again.full && again.bytes == 64ULL * 32ULL * 4ULL,
                     "invalidate() re-uploads every column");
    auto replacement = null_device();
    device.reset();
    ok = expect(surface->recreate_texture(*replacement), "the texture is recreated") && ok;
    ok = expect(surface->stats().texture_creations == 2, "creation is counted") && ok;
    const auto after_loss = surface->update();
    ok =
        expect(after_loss.full && !after_loss.failed, "a recreated texture is fully re-uploaded") &&
        ok;
    return ok;
}

bool failure_is_retried() {
    auto device = null_device();
    FailingRasterizer rasterizer;
    auto surface = chart::ChartSurface::make_sparkline(*device, rasterizer, spark_config(), 64);
    std::uint64_t index = 0;
    feed(surface->series(), index, 10, 1.0);
    const auto failed = surface->update();
    bool ok = expect(failed.failed && failed.bytes == 0, "a refused raster uploads nothing");
    rasterizer.fail = false;
    const auto retried = surface->update();
    ok = expect(!retried.failed && retried.full && retried.bytes == 40ULL * 16ULL * 4ULL,
                "the next update redraws and uploads everything") &&
         ok;
    return ok;
}

bool sparkline_surface_and_accessibility() {
    auto device = null_device();
    NoopRasterizer noop;
    auto surface = chart::ChartSurface::make_sparkline(*device, noop, spark_config(), 64, "cpu");
    auto a11y = surface->accessibility();
    bool ok = expect(a11y.role == "img" && a11y.label == "cpu" && a11y.value == "no data",
                     "an empty series reads as no data");
    ok = expect(surface->quads().count == 1 && surface->width() == 40 && surface->height() == 16,
                "a sparkline is one quad") &&
         ok;
    (void)surface->series().append({1.0, 0.25f});
    (void)surface->series().append({2.0, 0.75f});
    a11y = surface->accessibility();
    ok = expect(a11y.value == "latest 0.75, range 0.25 to 0.75, 2 samples", a11y.value.c_str()) &&
         ok;
    surface->set_label("memory");
    ok = expect(surface->accessibility().label == "memory", "the label can change") && ok;
    return ok;
}

chart::LineChartConfig two_series_config() {
    chart::LineChartConfig c = line_config();
    c.extra_series.push_back(chart::LineSeriesStyle{});
    return c;
}

bool multi_series_is_one_surface() {
    auto device = null_device();
    ColumnRasterizer fake;
    auto surface = chart::ChartSurface::make_line(*device, fake, two_series_config(), 4096, "two");
    bool ok = expect(surface->series_count() == 2, "extra_series adds a ring");
    std::uint64_t a = 0;
    std::uint64_t b = 7;
    for (int step = 0; step < 100; ++step) {
        feed(surface->series(0), a, 1, 0.0625);
        feed(surface->series(1), b, 1, 0.0625);
        const auto update = surface->update();
        ok = expect(!update.failed && update.changed, "a multi-series update succeeds") && ok;
    }
    // Only the second series moving still redraws.
    feed(surface->series(1), b, 3, 0.0625);
    ok = expect(surface->update().changed, "a change in any series redraws") && ok;
    ok = expect(!surface->update().changed, "unchanged series upload nothing") && ok;
    const auto a11y = surface->accessibility();
    ok = expect(a11y.value.find("series 1: latest") == 0 &&
                    a11y.value.find("; series 2: latest") != std::string::npos,
                a11y.value.c_str()) &&
         ok;
    return ok;
}

// The incremental multi-series raster must equal one drawn from scratch from the same rings.
bool multi_series_incremental_is_exact() {
    ColumnRasterizer fake;
    chart::ChartSeriesRing rings[2] = {chart::ChartSeriesRing(4096), chart::ChartSeriesRing(4096)};
    chart::LineChartRaster live(fake, two_series_config());
    std::uint64_t a = 0;
    std::uint64_t b = 7;
    bool ok = true;
    for (int step = 0; step < 400 && ok; ++step) {
        // Series 1 trails series 0 by a sample half the time, so they change independently.
        feed(rings[0], a, step % 7 == 0 ? 11 : 1, 0.0625);
        if (step % 2 == 0) {
            feed(rings[1], b, 1, 0.0625);
        }
        (void)live.update(rings);
        if (step % 13 != 0) {
            continue;
        }
        chart::LineChartRaster fresh(fake, two_series_config());
        (void)fresh.update(rings);
        const auto p = live.pixels();
        const auto q = fresh.pixels();
        ok = expect(std::equal(p.begin(), p.end(), q.begin(), q.end()),
                    "incremental two-series raster equals a fresh one");
    }
    return ok;
}

bool construction_is_validated() {
    auto device = null_device();
    NoopRasterizer noop;
    bool ok = true;
    try {
        (void)chart::ChartSurface::make_line(*device, noop, line_config(), 0);
        ok = expect(false, "a zero series capacity is refused");
    } catch (const std::invalid_argument&) {
    }
    chart::SparklineConfig bad = spark_config();
    bad.width = 0;
    try {
        (void)chart::ChartSurface::make_sparkline(*device, noop, bad, 8);
        ok = expect(false, "a zero-width raster is refused") && ok;
    } catch (const std::invalid_argument&) {
    }
    return ok;
}

} // namespace

int main() {
    bool ok = line_uploads_only_bands();
    ok = invalidate_and_device_loss() && ok;
    ok = failure_is_retried() && ok;
    ok = sparkline_surface_and_accessibility() && ok;
    ok = multi_series_is_one_surface() && ok;
    ok = multi_series_incremental_is_exact() && ok;
    ok = construction_is_validated() && ok;
    return ok ? 0 : 1;
}
