// SPDX-License-Identifier: MIT
//
// Pie, line and area animation pixels (docs/design/chart-apexcharts-parity.md section 3) through
// the ThorVG CPU rasterizer: contact sheets of the initial draw at fixed instants (start, 300 ms,
// 600 ms, finished) against tests/golden/baseline/chart_anim/*.png, bit-exact. Regenerate with
// `--update-goldens`. The line and area cells composite the retained texture through the raster's
// own clipped quads and opacity, the way paint_chart_surface draws them (the cut edge is floored to
// a whole column here; the GPU samples the fractional uv). Checks beside the goldens:
//
//  - the finished cell equals the never-animated render, byte for byte;
//  - two independent runs produce identical bytes.
//
// With ThorVG compiled out the test prints "chart-anim-golden: skipped" and CTest skips it.

#include "chart_line_support.hpp"
#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/chart/line_chart.hpp"
#include "tessera/ui/chart/pie_chart.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include <stb_image.h>
#include <stb_image_write.h>

#ifndef TESSERA_CHART_ANIM_GOLDEN_DIR
#error "TESSERA_CHART_ANIM_GOLDEN_DIR must point at tests/golden/baseline/chart_anim"
#endif

namespace {

using namespace tessera::test::chart_line;

constexpr std::uint32_t kMargin = 8;
constexpr std::array<double, 4> kInstants{0.0, 300.0, 600.0, 5000.0};
bool update_goldens = false;

struct Cell {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> rgba;
};

chart::PieChartConfig pie_config(bool animated) {
    chart::PieChartConfig c;
    c.width = 128;
    c.height = 128;
    c.inner_ratio = 0.5f;
    c.gap = 0.03f;
    c.colors = {path::Rgba8{70, 120, 220, 255}, path::Rgba8{240, 140, 60, 255},
                path::Rgba8{70, 170, 120, 255}, path::Rgba8{200, 80, 120, 255}};
    if (animated) {
        c.animations = chart::ChartAnimationOptions{};
    }
    return c;
}

chart::LineChartConfig line_config(bool animated, bool area) {
    chart::LineChartConfig c;
    c.width = 160;
    c.height = 80;
    c.pixels_per_second = 10.0;
    c.value_min = 0.0f;
    c.value_max = 1.0f;
    if (area) {
        c.fill = path::Rgba8{c.stroke.color.r, c.stroke.color.g, c.stroke.color.b, 64};
    }
    if (animated) {
        c.animations = chart::ChartAnimationOptions{};
    }
    return c;
}

Cell pie_cell(path::PathRasterizer& rasterizer, double instant, bool animated) {
    const std::vector<float> values{30.0f, 20.0f, 35.0f, 15.0f};
    chart::PieChartRaster raster(rasterizer, pie_config(animated));
    (void)raster.update(values);
    if (instant > 0.0) {
        (void)raster.advance(instant);
        (void)raster.update(values);
    }
    return {raster.width(), raster.height(),
            std::vector<std::uint8_t>(raster.pixels().begin(), raster.pixels().end())};
}

Cell line_cell(path::PathRasterizer& rasterizer, double instant, bool animated, bool area) {
    chart::LineChartRaster raster(rasterizer, line_config(animated, area));
    chart::ChartSeriesRing ring(512);
    std::uint64_t index = 0;
    feed(ring, index, 160, 0.1);
    (void)raster.update(ring);
    if (instant > 0.0) {
        (void)raster.advance(instant);
        (void)raster.update(ring);
    }
    Cell cell{
        raster.width(), raster.height(),
        std::vector<std::uint8_t>(static_cast<std::size_t>(raster.width()) * raster.height() * 4U)};
    const chart::ChartRasterQuads quads = raster.quads();
    for (std::uint32_t i = 0; i < quads.count; ++i) {
        const chart::ChartRasterQuad& q = quads.quads[i];
        const auto src0 =
            static_cast<std::uint32_t>(std::lround(q.u0 * static_cast<float>(cell.width)));
        const auto columns = static_cast<std::uint32_t>(std::floor(q.dst_width + 1e-4f));
        const auto dst0 = static_cast<std::uint32_t>(std::lround(q.dst_x));
        for (std::uint32_t y = 0; y < cell.height; ++y) {
            for (std::uint32_t x = 0; x < columns && dst0 + x < cell.width; ++x) {
                const std::uint8_t* s = raster.pixels().data() +
                                        (static_cast<std::size_t>(y) * cell.width + src0 + x) * 4U;
                std::uint8_t* d =
                    cell.rgba.data() + (static_cast<std::size_t>(y) * cell.width + dst0 + x) * 4U;
                std::copy(s, s + 3, d);
                d[3] = static_cast<std::uint8_t>(
                    std::lround(static_cast<float>(s[3]) * raster.opacity()));
            }
        }
    }
    return cell;
}

struct Sheet {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> rgba;
};

Sheet compose(const std::vector<Cell>& cells) {
    Sheet sheet;
    sheet.width = static_cast<std::uint32_t>(cells.size()) * (cells[0].width + kMargin) + kMargin;
    sheet.height = cells[0].height + 2 * kMargin;
    sheet.rgba.assign(static_cast<std::size_t>(sheet.width) * sheet.height * 4U, 255);
    for (std::size_t n = 0; n < cells.size(); ++n) {
        const std::uint32_t x0 =
            kMargin + static_cast<std::uint32_t>(n) * (cells[n].width + kMargin);
        for (std::uint32_t y = 0; y < cells[n].height; ++y) {
            for (std::uint32_t x = 0; x < cells[n].width; ++x) {
                const std::uint8_t* s =
                    cells[n].rgba.data() + (static_cast<std::size_t>(y) * cells[n].width + x) * 4U;
                std::uint8_t* d =
                    sheet.rgba.data() +
                    (static_cast<std::size_t>(kMargin + y) * sheet.width + x0 + x) * 4U;
                for (int c = 0; c < 3; ++c) {
                    d[c] = static_cast<std::uint8_t>((s[c] * s[3] + d[c] * (255U - s[3]) + 127U) /
                                                     255U);
                }
            }
        }
    }
    return sheet;
}

bool check_golden(const std::string& name, const Sheet& sheet) {
    const std::filesystem::path baseline =
        std::filesystem::path(TESSERA_CHART_ANIM_GOLDEN_DIR) / (name + ".png");
    if (update_goldens) {
        std::error_code error;
        std::filesystem::create_directories(baseline.parent_path(), error);
        const int wrote = stbi_write_png(baseline.string().c_str(), static_cast<int>(sheet.width),
                                         static_cast<int>(sheet.height), 4, sheet.rgba.data(),
                                         static_cast<int>(sheet.width) * 4);
        tessera::testing::out() << "chart-anim-golden: wrote " << baseline.string() << "\n";
        return expect(wrote != 0, "baseline written");
    }
    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc* decoded =
        stbi_load(baseline.string().c_str(), &width, &height, &channels, STBI_rgb_alpha);
    if (decoded == nullptr) {
        return expect(false, ("cannot read baseline " + baseline.string()).c_str());
    }
    const std::vector<std::uint8_t> expected(
        decoded, decoded + static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    stbi_image_free(decoded);
    const auto diff = tessera::rendering::golden::compare_rgba(
        {sheet.width, sheet.height}, sheet.rgba,
        {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)}, expected, 0);
    return expect(diff.mismatched == 0 && !diff.size_mismatch,
                  (name + " matches the baseline bit-exactly").c_str());
}

template<typename MakeCell>
bool run_sheet(const std::string& name, path::PathRasterizer& first, path::PathRasterizer& second,
               MakeCell make_cell) {
    std::vector<Cell> cells;
    std::vector<Cell> again;
    for (const double instant : kInstants) {
        cells.push_back(make_cell(first, instant, true));
        again.push_back(make_cell(second, instant, true));
    }
    bool ok = expect(compose(cells).rgba == compose(again).rgba,
                     "two independent runs produce identical bytes");
    ok = expect(cells.back().rgba == make_cell(first, 0.0, false).rgba,
                "the finished cell equals the never-animated render, byte for byte") &&
         ok;
    ok = expect(cells.front().rgba != cells.back().rgba && cells[1].rgba != cells[2].rgba,
                "the instants differ from one another") &&
         ok;
    return check_golden(name, compose(cells)) && ok;
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--update-goldens") {
            update_goldens = true;
        }
    }
    if (!path::path_backend_available(path::PathBackend::thorvg)) {
        tessera::testing::out() << "chart-anim-golden: skipped (ThorVG is not compiled in)\n";
        return 0;
    }
    auto first = path::make_path_rasterizer(path::PathBackend::thorvg);
    auto second = path::make_path_rasterizer(path::PathBackend::thorvg);
    if (!expect(first != nullptr && second != nullptr, "ThorVG rasterizers exist")) {
        return 1;
    }
    bool ok = run_sheet("anim_pie_light", *first, *second, pie_cell);
    ok = run_sheet(
             "anim_line_light", *first, *second,
             [](path::PathRasterizer& r, double t, bool a) { return line_cell(r, t, a, false); }) &&
         ok;
    ok = run_sheet(
             "anim_area_light", *first, *second,
             [](path::PathRasterizer& r, double t, bool a) { return line_cell(r, t, a, true); }) &&
         ok;
    return ok ? 0 : 1;
}
