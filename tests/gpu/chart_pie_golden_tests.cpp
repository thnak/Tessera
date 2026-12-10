// SPDX-License-Identifier: MIT
//
// Pie and Donut pixels (issue #1076) through the ThorVG CPU rasterizer:
//
//  - analytic: the colour at a slice's mid-angle is exactly its (opaque) fill, the donut hole and
//    the corners outside the circle stay the background, and a zero-value slice paints nothing;
//  - determinism: two independent runs produce identical bytes;
//  - golden: a pie and a donut side by side against tests/golden/baseline/chart_pie/pie_donut.png,
//    bit-exact. Regenerate with `--update-goldens` on the reference host.
//
// With ThorVG compiled out the test prints "chart-pie-golden: skipped" and CTest skips it.

#include "chart_line_support.hpp"
#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/chart/pie_chart.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <stb_image.h>
#include <stb_image_write.h>

#ifndef TESSERA_PIE_GOLDEN_DIR
#error "TESSERA_PIE_GOLDEN_DIR must point at tests/golden/baseline/chart_pie"
#endif

namespace {

using namespace tessera::test::chart_line;

constexpr std::uint32_t kSize = 128;
constexpr std::uint32_t kPanelWidth = 2 * kSize + 24;
constexpr std::uint32_t kPanelHeight = kSize + 16;
constexpr std::array<std::uint8_t, 4> kBackground{18, 22, 30, 255};
constexpr std::array<float, 5> kValues{40.0f, 25.0f, 20.0f, 0.0f, 15.0f};

bool update_goldens = false;

chart::PieChartConfig base_config() {
    chart::PieChartConfig c;
    c.width = kSize;
    c.height = kSize;
    c.colors = {path::Rgba8{56, 189, 248, 255}, path::Rgba8{163, 230, 53, 255},
                path::Rgba8{250, 204, 21, 255}, path::Rgba8{244, 114, 182, 255},
                path::Rgba8{167, 139, 250, 255}};
    return c;
}

chart::PieChartConfig donut_config() {
    chart::PieChartConfig c = base_config();
    c.inner_ratio = 0.55f;
    c.gap = 0.03f;
    return c;
}

const std::uint8_t* pixel(const chart::PieChartRaster& raster, std::uint32_t x, std::uint32_t y) {
    return raster.pixels().data() + (static_cast<std::size_t>(y) * raster.width() + x) * 4U;
}

bool is_color(const std::uint8_t* p, const path::Rgba8& c) {
    return p[0] == c.r && p[1] == c.g && p[2] == c.b && p[3] == c.a;
}

// The pixel at `fraction` of the outer radius along the middle of slice `index`.
const std::uint8_t* at_slice_middle(const chart::PieChartRaster& raster, std::size_t index,
                                    float fraction) {
    const chart::PieSlice slice = raster.slices()[index];
    const float angle = 0.5f * (slice.start + slice.end);
    const float r = raster.geometry().outer_radius * fraction;
    const auto x =
        static_cast<std::uint32_t>(std::lround(raster.geometry().center.x + r * std::cos(angle)));
    const auto y =
        static_cast<std::uint32_t>(std::lround(raster.geometry().center.y + r * std::sin(angle)));
    return pixel(raster, x, y);
}

bool analytic(path::PathRasterizer& rasterizer) {
    chart::PieChartRaster pie(rasterizer, base_config());
    const auto update = pie.update(kValues);
    bool ok = expect(update.changed && !update.failed, "the pie draws");
    for (std::size_t i = 0; i < kValues.size(); ++i) {
        if (kValues[i] == 0.0f) {
            continue;
        }
        ok = expect(is_color(at_slice_middle(pie, i, 0.7f), base_config().colors[i]),
                    "a slice's middle is its exact fill") &&
             ok;
    }
    ok = expect(pixel(pie, 0, 0)[3] == 0 && pixel(pie, kSize - 1, kSize - 1)[3] == 0,
                "outside the circle stays the transparent background") &&
         ok;
    chart::PieChartRaster donut(rasterizer, donut_config());
    (void)donut.update(kValues);
    ok = expect(pixel(donut, kSize / 2, kSize / 2)[3] == 0, "the donut hole is empty") && ok;
    ok = expect(is_color(at_slice_middle(donut, 0, 0.8f), donut_config().colors[0]),
                "a donut slice's middle is its exact fill") &&
         ok;
    return ok;
}

void blend_into(std::vector<std::uint8_t>& image, const chart::PieChartRaster& raster,
                std::uint32_t x0, std::uint32_t y0) {
    for (std::uint32_t y = 0; y < raster.height(); ++y) {
        for (std::uint32_t x = 0; x < raster.width(); ++x) {
            const std::uint8_t* src = pixel(raster, x, y);
            std::uint8_t* dst =
                image.data() + (static_cast<std::size_t>(y0 + y) * kPanelWidth + x0 + x) * 4U;
            const unsigned alpha = src[3];
            for (int channel = 0; channel < 3; ++channel) {
                dst[channel] = static_cast<std::uint8_t>(
                    (src[channel] * alpha + dst[channel] * (255U - alpha) + 127U) / 255U);
            }
        }
    }
}

std::vector<std::uint8_t> panel(path::PathRasterizer& rasterizer) {
    std::vector<std::uint8_t> image(static_cast<std::size_t>(kPanelWidth) * kPanelHeight * 4U);
    for (std::size_t i = 0; i < image.size(); i += 4) {
        std::copy(kBackground.begin(), kBackground.end(),
                  image.begin() + static_cast<std::ptrdiff_t>(i));
    }
    chart::PieChartRaster pie(rasterizer, base_config());
    chart::PieChartRaster donut(rasterizer, donut_config());
    (void)pie.update(kValues);
    (void)donut.update(kValues);
    blend_into(image, pie, 8, 8);
    blend_into(image, donut, 16 + kSize, 8);
    return image;
}

bool check_golden(const std::string& name, const std::vector<std::uint8_t>& pixels) {
    const std::filesystem::path baseline =
        std::filesystem::path(TESSERA_PIE_GOLDEN_DIR) / (name + ".png");
    if (update_goldens) {
        std::error_code error;
        std::filesystem::create_directories(baseline.parent_path(), error);
        const int wrote = stbi_write_png(baseline.string().c_str(), static_cast<int>(kPanelWidth),
                                         static_cast<int>(kPanelHeight), 4, pixels.data(),
                                         static_cast<int>(kPanelWidth) * 4);
        tessera::testing::out() << "chart-pie-golden: wrote " << baseline.string() << "\n";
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
        {kPanelWidth, kPanelHeight}, pixels,
        {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)}, expected, 0);
    return expect(diff.mismatched == 0 && !diff.size_mismatch,
                  (name + " matches the baseline bit-exactly").c_str());
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--update-goldens") {
            update_goldens = true;
        }
    }
    if (!path::path_backend_available(path::PathBackend::thorvg)) {
        tessera::testing::out() << "chart-pie-golden: skipped (ThorVG is not compiled in)\n";
        return 0;
    }
    auto rasterizer = path::make_path_rasterizer(path::PathBackend::thorvg);
    auto second = path::make_path_rasterizer(path::PathBackend::thorvg);
    if (!expect(rasterizer != nullptr && second != nullptr, "ThorVG rasterizers exist")) {
        return 1;
    }
    bool ok = analytic(*rasterizer);
    const auto image = panel(*rasterizer);
    ok = expect(image == panel(*second), "two independent runs produce identical bytes") && ok;
    ok = check_golden("pie_donut", image) && ok;
    return ok ? 0 : 1;
}
