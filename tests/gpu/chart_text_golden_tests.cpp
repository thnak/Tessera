// SPDX-License-Identifier: MIT
//
// Text on the options chart (docs/design/chart-text.md) through the ThorVG CPU rasterizer and the
// engine's real font (HarfBuzz shaping, FreeType glyphs, NotoSans from tests/fixtures/fonts):
//
//  - analytic: the font backend measures and rasterizes sanely, tick labels stay inside the image
//    and left of the plot, the title's ink is where the layout says;
//  - determinism: two independent runs produce identical bytes;
//  - golden: the panels below against tests/golden/baseline/chart_text/*.png, bit-exact. Regenerate
//    with `--update-goldens` on the reference host.
//
// The text is part of the retained chart image, so a hosted surface shows exactly these pixels
// (the hosted equality of the other chart goldens does not need repeating for text).
//
// With ThorVG compiled out the test prints "chart-text-golden: skipped" and CTest skips it.

#include "chart_fill_support.hpp"
#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/chart/chart_text_font.hpp"
#include "tessera/ui/chart/options_chart.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <stb_image.h>
#include <stb_image_write.h>

#ifndef TESSERA_CHART_TEXT_GOLDEN_DIR
#error "TESSERA_CHART_TEXT_GOLDEN_DIR must point at tests/golden/baseline/chart_text"
#endif
#ifndef TESSERA_CHART_TEXT_FONT
#error "TESSERA_CHART_TEXT_FONT must name the NotoSans test font"
#endif

namespace {

namespace chart = tessera::ui::chart;
namespace path = tessera::rendering::path;
using tessera::test::chart_fill::expect;
using tessera::test::chart_fill::g_failures;

constexpr std::uint32_t kChartW = 360;
constexpr std::uint32_t kChartH = 240;
constexpr std::uint32_t kMargin = 8;
constexpr std::array<std::uint8_t, 4> kLight{255, 255, 255, 255};
constexpr std::array<std::uint8_t, 4> kDark{18, 22, 30, 255};

bool update_goldens = false;
std::unique_ptr<chart::FontChartTextBackend> g_font;

struct Cell {
    chart::ChartSpec spec;
    float scale = 1.0f;
};

struct Panel {
    std::vector<Cell> cells; // laid left to right
    bool dark = false;
    [[nodiscard]] std::uint32_t width() const {
        std::uint32_t w = kMargin;
        for (const Cell& c : cells) {
            w += static_cast<std::uint32_t>(static_cast<float>(kChartW) * c.scale) + kMargin;
        }
        return w;
    }
    [[nodiscard]] std::uint32_t height() const {
        std::uint32_t h = 0;
        for (const Cell& c : cells) {
            h = std::max(h, static_cast<std::uint32_t>(static_cast<float>(kChartH) * c.scale));
        }
        return h + 2 * kMargin;
    }
};

chart::ChartSpec themed(chart::ChartSpec s, bool dark) {
    s.options.theme.mode = dark ? chart::ChartThemeMode::Dark : chart::ChartThemeMode::Light;
    return s;
}

chart::ChartSpec quarters(bool dark = false) {
    chart::ChartSpec s;
    s.type = chart::ChartType::Bar;
    s.options.xaxis.categories = {"Q1", "Q2", "Q3", "Q4"};
    s.series = {{"Revenue", {40, -15, 55, 30}, {}}, {"Cost", {25, 20, 35, -10}, {}}};
    s.options.title.text = "Quarterly results";
    s.options.subtitle.text = "Revenue and cost, in thousands";
    s.options.xaxis.title.text = "Quarter";
    s.options.yaxis.title.text = "Thousands";
    return themed(s, dark);
}

chart::ChartSpec months(chart::ChartType type, std::size_t count) {
    static const char* const kNames[] = {"January",   "February", "March",    "April",
                                         "May",       "June",     "July",     "August",
                                         "September", "October",  "November", "December"};
    chart::ChartSpec s;
    s.type = type;
    std::vector<double> a;
    std::vector<double> b;
    for (std::size_t i = 0; i < count; ++i) {
        s.options.xaxis.categories.push_back(count <= 12 ? kNames[i]
                                                         : "Day " + std::to_string(i + 1));
        a.push_back(1200.0 + 340.0 * std::sin(static_cast<double>(i) * 0.7) +
                    90.0 * static_cast<double>(i));
        b.push_back(800.0 + 200.0 * std::cos(static_cast<double>(i) * 0.5));
    }
    s.series = {{"Visits", a, {}}, {"Signups", b, {}}};
    return s;
}

chart::ChartSpec scatter(bool dark = false) {
    chart::ChartSpec s;
    s.type = chart::ChartType::Scatter;
    s.series = {{"A", {}, {{1, 2.5, 0}, {2, 5, 0}, {3, 3.5, 0}, {4, 7, 0}, {5, 6, 0}}},
                {"B", {}, {{1.5, 6, 0}, {2.5, 1.5, 0}, {3.5, 5, 0}, {4.5, 2, 0}}}};
    s.options.xaxis.title.text = "Dose";
    s.options.yaxis.title.text = "Response";
    s.options.title.text = "Dose response";
    return themed(s, dark);
}

chart::OptionsChartConfig config_for(const Cell& cell) {
    chart::OptionsChartConfig c;
    c.width = static_cast<std::uint32_t>(static_cast<float>(kChartW) * cell.scale);
    c.height = static_cast<std::uint32_t>(static_cast<float>(kChartH) * cell.scale);
    c.spec = cell.spec;
    c.text = {g_font.get(), cell.scale};
    return c;
}

void blend(std::vector<std::uint8_t>& image, std::uint32_t stride, std::uint32_t x, std::uint32_t y,
           const std::uint8_t* src) {
    std::uint8_t* dst = image.data() + (static_cast<std::size_t>(y) * stride + x) * 4U;
    const unsigned alpha = src[3];
    for (int channel = 0; channel < 3; ++channel) {
        dst[channel] = static_cast<std::uint8_t>(
            (src[channel] * alpha + dst[channel] * (255U - alpha) + 127U) / 255U);
    }
}

std::vector<std::uint8_t> composite(path::PathRasterizer& rasterizer, const Panel& panel) {
    const std::uint32_t pw = panel.width();
    std::vector<std::uint8_t> image(static_cast<std::size_t>(pw) * panel.height() * 4U);
    const auto& bg = panel.dark ? kDark : kLight;
    for (std::size_t i = 0; i < image.size(); i += 4) {
        std::copy(bg.begin(), bg.end(), image.begin() + static_cast<std::ptrdiff_t>(i));
    }
    std::uint32_t x0 = kMargin;
    for (const Cell& cell : panel.cells) {
        chart::OptionsChartRaster raster(rasterizer, config_for(cell));
        const auto update = raster.update();
        if (!update.changed || update.failed) {
            expect(false, "the options chart with text draws");
            return {};
        }
        for (std::uint32_t y = 0; y < raster.height(); ++y) {
            for (std::uint32_t x = 0; x < raster.width(); ++x) {
                blend(image, pw, x0 + x, kMargin + y,
                      raster.pixels().data() +
                          (static_cast<std::size_t>(y) * raster.width() + x) * 4U);
            }
        }
        x0 += raster.width() + kMargin;
    }
    return image;
}

bool check_golden(const std::string& name, const std::vector<std::uint8_t>& pixels,
                  const Panel& panel) {
    const std::filesystem::path baseline =
        std::filesystem::path(TESSERA_CHART_TEXT_GOLDEN_DIR) / (name + ".png");
    if (update_goldens) {
        std::error_code error;
        std::filesystem::create_directories(baseline.parent_path(), error);
        const int wrote = stbi_write_png(baseline.string().c_str(), static_cast<int>(panel.width()),
                                         static_cast<int>(panel.height()), 4, pixels.data(),
                                         static_cast<int>(panel.width()) * 4);
        tessera::testing::out() << "chart-text-golden: wrote " << baseline.string() << "\n";
        expect(wrote != 0, "baseline written");
        return wrote != 0;
    }
    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc* decoded =
        stbi_load(baseline.string().c_str(), &width, &height, &channels, STBI_rgb_alpha);
    if (decoded == nullptr) {
        expect(false, ("cannot read baseline " + baseline.string()).c_str());
        return false;
    }
    const std::vector<std::uint8_t> expected(
        decoded, decoded + static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    stbi_image_free(decoded);
    const auto diff = tessera::rendering::golden::compare_rgba(
        {panel.width(), panel.height()}, pixels,
        {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)}, expected, 0);
    const bool same = diff.mismatched == 0 && !diff.size_mismatch;
    expect(same, (name + " matches the baseline bit-exactly").c_str());
    return same;
}

void font_backend() {
    const chart::ChartTextBackend& f = *g_font;
    const float w12 = f.width("Hello", 12.0f);
    const float w24 = f.width("Hello", 24.0f);
    expect(w12 > 20.0f && w12 < 40.0f && std::fabs(w24 - 2.0f * w12) < 0.1f * w24,
           "the advance of a word scales with the font size");
    expect(f.ascent(12.0f) > 8.0f && f.ascent(12.0f) < 14.0f && f.descent(12.0f) > 1.0f &&
               f.descent(12.0f) < 5.0f,
           "ascent and descent are plausible for the face");
    const chart::ChartTextBitmap a = f.rasterize("A", 24.0f);
    const auto peak = a.coverage.empty() ? 0 : *std::ranges::max_element(a.coverage);
    expect(a.width > 8 && a.height > 12 && peak > 200 && a.origin_y > 8,
           "a glyph rasterizes to a coverage bitmap above the baseline");
    expect(f.rasterize(" ", 12.0f).coverage.empty(), "a space has no ink");
    expect(f.rasterize("Hello", 12.0f).coverage == f.rasterize("Hello", 12.0f).coverage,
           "rasterizing twice gives the same coverage");
}

void layout_with_real_font(path::PathRasterizer& rasterizer) {
    const Cell cell{quarters(), 1.0f};
    chart::OptionsChartRaster raster(rasterizer, config_for(cell));
    (void)raster.update();
    const chart::ChartTextLayout& text = raster.scene().text;
    bool inside = text.plot.width > 100.0f;
    for (const chart::ChartTextRun& run : text.runs) {
        const float w = g_font->width(run.text, run.px);
        const float left = run.anchor == chart::ChartTextAnchor::Middle ? run.x - w * 0.5f
                           : run.anchor == chart::ChartTextAnchor::End  ? run.x - w
                                                                        : run.x;
        if (run.rotation == 0.0f) {
            inside = inside && left >= 0.0f && left + w <= static_cast<float>(kChartW);
        }
    }
    expect(inside, "every horizontal run is inside the image");
    const chart::ChartTextRun* title = nullptr;
    for (const chart::ChartTextRun& r : text.runs) {
        if (r.text == "Quarterly results") {
            title = &r;
        }
    }
    bool ink = false;
    if (title != nullptr) {
        for (int dy = -10; dy < 0 && !ink; ++dy) {
            for (int dx = 0; dx < 40 && !ink; ++dx) {
                const auto x =
                    static_cast<std::uint32_t>(title->x) + static_cast<std::uint32_t>(dx);
                const auto y = static_cast<std::uint32_t>(static_cast<int>(title->y) + dy);
                ink = raster.pixels()[(static_cast<std::size_t>(y) * kChartW + x) * 4 + 3] > 200;
            }
        }
    }
    expect(ink, "the title's ink is above its baseline in the image");
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--update-goldens") {
            update_goldens = true;
        }
    }
    const auto rasterizer = path::make_path_rasterizer(path::PathBackend::thorvg);
    if (rasterizer == nullptr) {
        tessera::testing::out() << "chart-text-golden: skipped (ThorVG is not compiled in)\n";
        return 0;
    }
    const auto second = path::make_path_rasterizer(path::PathBackend::thorvg);
    auto face = tessera::ui::text::FontFace::load_from_file(TESSERA_CHART_TEXT_FONT);
    if (!face.has_value()) {
        tessera::testing::err() << "chart-text-golden: cannot load the test font\n";
        return 1;
    }
    g_font = std::make_unique<chart::FontChartTextBackend>(*face);

    font_backend();
    layout_with_real_font(*rasterizer);

    std::map<std::string, Panel> panels;
    {
        chart::ChartSpec line = months(chart::ChartType::Line, 6);
        line.options.yaxis.labels.format.number.prefix = "$";
        line.options.yaxis.labels.format.number.compact = true;
        line.options.legend.position = chart::ChartLegendPosition::Right;
        line.options.title.text = "Sessions";
        line.options.title.align = chart::ChartTextAlign::Center;
        panels["labels_light"] = {{{quarters(), 1.0f}, {line, 1.0f}}, false};
        panels["labels_dark"] = {{{quarters(true), 1.0f}, {scatter(true), 1.0f}}, true};
    }
    {
        chart::ChartSpec rotated = months(chart::ChartType::Line, 12);
        rotated.options.xaxis.labels.rotate = -45.0f;
        rotated.options.legend.show = false;
        chart::ChartSpec skipped = months(chart::ChartType::Area, 30);
        skipped.options.legend.show = false;
        chart::ChartSpec horizontal = months(chart::ChartType::Bar, 5);
        horizontal.options.bar.horizontal = true;
        horizontal.options.xaxis.categories = {"A very long category name", "Medium name", "Short",
                                               "Another long category", "X"};
        horizontal.options.yaxis.labels.trim = true;
        horizontal.options.yaxis.labels.max_length = 14;
        horizontal.options.legend.position = chart::ChartLegendPosition::Top;
        panels["axis_labels_light"] = {{{rotated, 1.0f}, {skipped, 1.0f}, {horizontal, 1.0f}},
                                       false};
    }
    {
        chart::ChartSpec grouped = quarters();
        grouped.options.data_labels.enabled = true;
        grouped.options.title.text = {};
        grouped.options.subtitle.text = {};
        chart::ChartSpec stacked = grouped;
        stacked.options.bar.stacked = true;
        stacked.options.bar.border_radius = 4.0f;
        chart::ChartSpec line = months(chart::ChartType::Line, 6);
        line.options.data_labels.enabled = true;
        line.options.data_labels.format.number.thousands = true;
        line.options.data_labels.format.number.decimals = 0;
        line.options.markers.size = 3.0f;
        line.options.legend.show = false;
        chart::ChartSpec dots = scatter();
        dots.options.data_labels.enabled = true;
        dots.options.legend.show = false;
        panels["data_labels_light"] = {
            {{grouped, 1.0f}, {stacked, 1.0f}, {line, 1.0f}, {dots, 1.0f}}, false};
    }
    {
        Panel legends;
        for (const chart::ChartLegendPosition position :
             {chart::ChartLegendPosition::Top, chart::ChartLegendPosition::Left,
              chart::ChartLegendPosition::Right, chart::ChartLegendPosition::Bottom}) {
            chart::ChartSpec s = months(chart::ChartType::Line, 6);
            s.options.legend.position = position;
            legends.cells.push_back({s, 1.0f});
        }
        panels["legend_positions_light"] = legends;
        panels["scaled_2x_light"] = {{{quarters(), 2.0f}}, false};
    }

    for (const auto& [name, panel] : panels) {
        const auto image = composite(*rasterizer, panel);
        expect(!image.empty() && image == composite(*second, panel),
               "two independent runs produce identical bytes");
        check_golden(name, image, panel);
    }
    if (g_failures == 0) {
        tessera::testing::out() << "chart-text-golden: ok\n";
    }
    return g_failures == 0 ? 0 : 1;
}
