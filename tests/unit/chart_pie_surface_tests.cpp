// SPDX-License-Identifier: MIT
//
// Pie and Donut raster and surface (issue #1076, docs/specs/chart-line-v1.md section 9): redraw
// only on a value change, full-image uploads, per-slice rasterization, accessibility text, failure
// retry and construction validation, on the null device with a counting rasterizer. The ThorVG
// pixels are checked by tests/gpu/chart_pie_golden_tests.cpp.

#include "chart_line_support.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/ui/chart/chart_surface.hpp"
#include "tessera/ui/chart/pie_chart.hpp"

#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace tessera::test::chart_line;
namespace rhi = tessera::rendering::rhi;

chart::PieChartConfig pie_config() {
    chart::PieChartConfig c;
    c.width = 64;
    c.height = 64;
    c.colors = {path::Rgba8{255, 0, 0, 255}, path::Rgba8{0, 255, 0, 255},
                path::Rgba8{0, 0, 255, 255}};
    c.labels = {"EU", "US", ""};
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
    rasterize(std::span<const path::PathShape>, const path::RasterTarget&) override {
        if (fail) {
            return std::unexpected(path::RasterError::invalid_target);
        }
        return path::RasterStats{1};
    }
    bool fail = true;
};

bool redraws_only_on_change() {
    NoopRasterizer noop;
    chart::PieChartRaster raster(noop, pie_config());
    const std::vector<float> values{30.0f, 20.0f, 50.0f};
    const auto first = raster.update(values);
    bool ok = expect(first.changed && first.full && first.band_count == 1 &&
                         first.bands[0].width == 64 && !first.failed,
                     "the first update draws the whole image");
    ok = expect(noop.calls == 3, "one rasterize call per slice") && ok;
    ok = expect(!raster.update(values).changed && noop.calls == 3, "equal values draw nothing") &&
         ok;
    const std::vector<float> next{30.0f, 25.0f, 50.0f};
    ok = expect(raster.update(next).changed && noop.calls == 6, "a changed value redraws") && ok;
    // NaN and negatives count as zero: a zero-sweep slice is skipped, and repeating them is idle.
    const std::vector<float> junk{std::numeric_limits<float>::quiet_NaN(), -3.0f, 10.0f};
    const auto cleaned = raster.update(junk);
    ok =
        expect(cleaned.changed && noop.calls == 7, "non-finite and negative values are zero") && ok;
    ok = expect(!raster.update(junk).changed, "NaN does not look like a change every call") && ok;
    raster.invalidate();
    ok = expect(raster.update(junk).changed, "invalidate() redraws") && ok;
    return ok;
}

bool hit_test_follows_the_values() {
    NoopRasterizer noop;
    chart::PieChartRaster raster(noop, pie_config());
    const std::vector<float> values{25.0f, 25.0f, 50.0f};
    (void)raster.update(values);
    // 12 o'clock start, clockwise: slice 0 is the top-right quarter, slice 2 the left half.
    bool ok = expect(raster.slice_at({48.0f, 16.0f}) == std::optional<std::size_t>(0),
                     "top right is slice 0");
    ok = expect(raster.slice_at({48.0f, 48.0f}) == std::optional<std::size_t>(1),
                "bottom right is slice 1") &&
         ok;
    ok = expect(raster.slice_at({10.0f, 32.0f}) == std::optional<std::size_t>(2),
                "left is slice 2") &&
         ok;
    ok =
        expect(!raster.slice_at({0.5f, 0.5f}).has_value(), "outside the circle hits nothing") && ok;
    return ok;
}

bool surface_uploads_and_describes() {
    auto device = null_device();
    NoopRasterizer noop;
    auto surface = chart::ChartSurface::make_pie(*device, noop, pie_config(), "Share");
    bool ok = expect(surface->series_count() == 3 && surface->quads().count == 1 &&
                         surface->width() == 64 && surface->height() == 64,
                     "a pie surface has a ring per slice and one quad");
    ok = expect(surface->accessibility().value == "no data", "no values read as no data") && ok;
    ok = expect(surface->update().changed && !surface->update().changed,
                "no values: one blank draw, then idle") &&
         ok;
    (void)surface->set_value(0, 30.0f);
    (void)surface->set_value(1, 20.0f);
    (void)surface->set_value(2, 50.0f);
    ok = expect(!surface->set_value(3, 1.0f), "an out-of-range slice is refused") && ok;
    const auto first = surface->update();
    ok = expect(first.changed && first.full && first.bytes == 64ULL * 64ULL * 4ULL && !first.failed,
                "the first update uploads the whole image") &&
         ok;
    ok = expect(!surface->update().changed, "unchanged values upload nothing") && ok;
    (void)surface->set_value(1, 70.0f);
    ok = expect(surface->update().changed, "a changed slice re-uploads") && ok;
    const auto a11y = surface->accessibility();
    ok = expect(a11y.role == "img" && a11y.label == "Share" &&
                    a11y.value == "EU: 30 (20%); US: 70 (47%); slice 3: 50 (33%)",
                a11y.value.c_str()) &&
         ok;
    return ok;
}

bool failure_is_retried_and_config_validated() {
    auto device = null_device();
    FailingRasterizer rasterizer;
    auto surface = chart::ChartSurface::make_pie(*device, rasterizer, pie_config(), "x");
    (void)surface->set_value(0, 1.0f);
    const auto failed = surface->update();
    bool ok = expect(failed.failed && failed.bytes == 0, "a refused raster uploads nothing");
    rasterizer.fail = false;
    const auto retried = surface->update();
    ok = expect(!retried.failed && retried.full && retried.bytes == 64ULL * 64ULL * 4ULL,
                "the next update redraws and uploads everything") &&
         ok;
    chart::PieChartConfig bad = pie_config();
    bad.colors.clear();
    try {
        (void)chart::ChartSurface::make_pie(*device, rasterizer, bad);
        ok = expect(false, "a pie without slices is refused") && ok;
    } catch (const std::invalid_argument&) {
    }
    bad = pie_config();
    bad.width = 0;
    try {
        (void)chart::ChartSurface::make_pie(*device, rasterizer, bad);
        ok = expect(false, "a zero-width raster is refused") && ok;
    } catch (const std::invalid_argument&) {
    }
    return ok;
}

} // namespace

int main() {
    bool ok = redraws_only_on_change();
    ok = hit_test_follows_the_values() && ok;
    ok = surface_uploads_and_describes() && ok;
    ok = failure_is_retried_and_config_validated() && ok;
    return ok ? 0 : 1;
}
