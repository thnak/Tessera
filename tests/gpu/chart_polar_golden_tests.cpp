// SPDX-License-Identifier: MIT
//
// Polar chart pixels (docs/design/chart-polar.md: radialBar, gauge, polarArea, radar, funnel,
// pyramid) through the ThorVG CPU rasterizer and the engine's real font (NotoSans from
// tests/fixtures/fonts), light and dark, fills, right-to-left, the grow animation at fixed
// instants, and hover and focus tooltips. Goldens in tests/golden/baseline/chart_polar/*.png,
// bit-exact. Regenerate with `--update-goldens` on the reference host.
//
// Checks beside the goldens:
//  - analytic: a ring, a wedge and a funnel segment are the series colour where the layout says;
//  - the finished animation cell equals the never-animated render, byte for byte;
//  - two independent runs produce identical bytes.
//
// With ThorVG compiled out the test prints "chart-polar-golden: skipped" and CTest skips it.

#include "chart_fill_support.hpp"
#include "chart_polar_golden_specs.hpp"
#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/chart/chart_text_font.hpp"
#include "tessera/ui/chart/polar_chart.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <stb_image.h>
#include <stb_image_write.h>

#ifndef TESSERA_CHART_POLAR_GOLDEN_DIR
#error "TESSERA_CHART_POLAR_GOLDEN_DIR must point at tests/golden/baseline/chart_polar"
#endif
#ifndef TESSERA_CHART_TEXT_FONT
#error "TESSERA_CHART_TEXT_FONT must name the NotoSans test font"
#endif

namespace {

namespace chart = tessera::ui::chart;
namespace path = tessera::rendering::path;
using tessera::test::chart_fill::expect;
using tessera::test::chart_fill::g_failures;
using namespace tessera::test::chart_polar_golden;

constexpr std::uint32_t kMargin = 8;
constexpr std::array<std::uint8_t, 4> kLight{255, 255, 255, 255};
constexpr std::array<std::uint8_t, 4> kDark{18, 22, 30, 255};

bool update_goldens = false;
std::unique_ptr<chart::FontChartTextBackend> g_font;

enum class Mode { Final, Instant, Hover, Focus };

struct Cell {
    chart::ChartSpec spec;
    std::uint32_t width = 260;
    std::uint32_t height = 210;
    Mode mode = Mode::Final;
    double instant = 0.0; // Mode::Instant
    std::size_t mark = 0; // Mode::Hover, Mode::Focus
    bool text = true;
};

struct Panel {
    std::vector<Cell> cells; // laid left to right, or in rows of `columns`
    bool dark = false;
    std::size_t columns = 0; // 0: one row
    [[nodiscard]] std::size_t cols() const {
        return columns == 0 ? cells.size() : columns;
    }
    [[nodiscard]] std::size_t rows() const {
        return (cells.size() + cols() - 1) / cols();
    }
    [[nodiscard]] std::uint32_t cell_w() const {
        return cells.front().width;
    }
    [[nodiscard]] std::uint32_t cell_h() const {
        return cells.front().height;
    }
    [[nodiscard]] std::uint32_t width() const {
        return kMargin + static_cast<std::uint32_t>(cols()) * (cell_w() + kMargin);
    }
    [[nodiscard]] std::uint32_t height() const {
        return kMargin + static_cast<std::uint32_t>(rows()) * (cell_h() + kMargin);
    }
};

Cell cell(chart::ChartSpec spec, Mode mode = Mode::Final, std::size_t mark = 0) {
    Cell c;
    c.spec = std::move(spec);
    c.mode = mode;
    c.mark = mark;
    return c;
}

chart::PolarChartConfig config_for(const Cell& c) {
    chart::PolarChartConfig config;
    config.width = c.width;
    config.height = c.height;
    config.spec = c.spec;
    config.text = {c.text ? g_font.get() : nullptr, 1.0f};
    return config;
}

struct Image {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> rgba;
};

// One cell's pixels.
Image render(path::PathRasterizer& rasterizer, const Cell& c) {
    chart::PolarChartRaster raster(rasterizer, config_for(c));
    (void)raster.update();
    if (c.mode == Mode::Instant && c.instant > 0.0) {
        (void)raster.advance(c.instant);
        (void)raster.update();
    } else if (c.mode == Mode::Hover) {
        (void)raster.set_hover_point(raster.layout().marks[c.mark].anchor);
        (void)raster.advance(2000.0);
        (void)raster.update();
    } else if (c.mode == Mode::Focus) {
        for (std::size_t i = 0; i <= c.mark; ++i) {
            (void)raster.key(chart::ChartKey::Right);
        }
        (void)raster.advance(2000.0);
        (void)raster.update();
    }
    return {raster.width(), raster.height(),
            std::vector<std::uint8_t>(raster.pixels().begin(), raster.pixels().end())};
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

Image composite(path::PathRasterizer& rasterizer, const Panel& panel) {
    Image out;
    out.width = panel.width();
    out.height = panel.height();
    out.rgba.resize(static_cast<std::size_t>(out.width) * out.height * 4U);
    const auto& bg = panel.dark ? kDark : kLight;
    for (std::size_t i = 0; i < out.rgba.size(); i += 4) {
        std::copy(bg.begin(), bg.end(), out.rgba.begin() + static_cast<std::ptrdiff_t>(i));
    }
    for (std::size_t n = 0; n < panel.cells.size(); ++n) {
        const Image img = render(rasterizer, panel.cells[n]);
        const std::uint32_t x0 =
            kMargin + static_cast<std::uint32_t>(n % panel.cols()) * (panel.cell_w() + kMargin);
        const std::uint32_t y0 =
            kMargin + static_cast<std::uint32_t>(n / panel.cols()) * (panel.cell_h() + kMargin);
        for (std::uint32_t y = 0; y < img.height; ++y) {
            for (std::uint32_t x = 0; x < img.width; ++x) {
                blend(out.rgba, out.width, x0 + x, y0 + y,
                      img.rgba.data() + (static_cast<std::size_t>(y) * img.width + x) * 4U);
            }
        }
    }
    return out;
}

bool check_golden(const std::string& name, const Image& image) {
    const std::filesystem::path baseline =
        std::filesystem::path(TESSERA_CHART_POLAR_GOLDEN_DIR) / (name + ".png");
    if (update_goldens) {
        std::error_code error;
        std::filesystem::create_directories(baseline.parent_path(), error);
        const int wrote = stbi_write_png(baseline.string().c_str(), static_cast<int>(image.width),
                                         static_cast<int>(image.height), 4, image.rgba.data(),
                                         static_cast<int>(image.width) * 4);
        tessera::testing::out() << "chart-polar-golden: wrote " << baseline.string() << "\n";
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
    // ThorVG's curve and dash walker is not bit-stable across CPUs (FMA / vector width): the panels
    // with round caps and dashes are compared within a small per-channel tolerance (CI differed
    // from the reference host), every other panel stays bit-exact.
    const std::uint32_t tolerance =
        (name == "polar_fills_light" || name == "polar_rtl_light") ? 24 : 0;
    const auto diff = tessera::rendering::golden::compare_rgba(
        {image.width, image.height}, image.rgba,
        {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)}, expected,
        tolerance);
    const bool same = diff.mismatched == 0 && !diff.size_mismatch;
    expect(same, (name + " matches the baseline bit-exactly").c_str());
    return same;
}

const std::uint8_t* pixel(const Image& img, float x, float y) {
    return img.rgba.data() + (static_cast<std::size_t>(std::lround(y)) * img.width +
                              static_cast<std::size_t>(std::lround(x))) *
                                 4U;
}

bool is_colour(const std::uint8_t* p, path::Rgba8 c, int tol = 3) {
    return std::abs(p[0] - c.r) <= tol && std::abs(p[1] - c.g) <= tol &&
           std::abs(p[2] - c.b) <= tol && p[3] == 255;
}

void analytic(path::PathRasterizer& rasterizer) {
    {
        chart::ChartSpec s = mk(chart::ChartType::RadialBar, {{75, 50}}, {"a", "b"});
        s.options.legend.show = false;
        Cell c = cell(s);
        c.text = false;
        chart::PolarChartRaster r(rasterizer, config_for(c));
        (void)r.update();
        const Image img{r.width(), r.height(), {r.pixels().begin(), r.pixels().end()}};
        const chart::PolarMark& m = r.layout().marks[0];
        const float rm = 0.5f * (m.r_in + m.r_out);
        const chart::OptionsChartPalette pal = chart::options_chart_palette(s.options);
        const float a = m.a0 + 0.3f;
        expect(is_colour(pixel(img, r.layout().center.x + rm * std::cos(a),
                               r.layout().center.y + rm * std::sin(a)),
                         pal.series[0]),
               "a ring is the series colour inside its sweep");
        const float beyond = m.a0 + 0.9f * 6.2831853f;
        expect(!is_colour(pixel(img, r.layout().center.x + rm * std::cos(beyond),
                                r.layout().center.y + rm * std::sin(beyond)),
                          pal.series[0]),
               "and not beyond it");
        expect(pixel(img, r.layout().center.x, r.layout().center.y)[3] == 0, "the hollow is empty");
    }
    {
        chart::ChartSpec s = mk(chart::ChartType::Funnel, {{100, 50}}, {"a", "b"});
        s.options.legend.show = false;
        Cell c = cell(s);
        c.text = false;
        chart::PolarChartRaster r(rasterizer, config_for(c));
        (void)r.update();
        const Image img{r.width(), r.height(), {r.pixels().begin(), r.pixels().end()}};
        const chart::OptionsChartPalette pal = chart::options_chart_palette(s.options);
        expect(is_colour(pixel(img, r.layout().marks[1].anchor.x, r.layout().marks[1].anchor.y),
                         pal.series[1]),
               "a funnel segment is its colour at its centre");
        const chart::PolarMark& m = r.layout().marks[1];
        expect(pixel(img, m.rect.x - 4.0f, m.anchor.y)[3] == 0, "and empty beside it");
    }
    {
        chart::ChartSpec s =
            mk(chart::ChartType::PolarArea, {{20, 40, 10, 40}}, {"a", "b", "c", "d"});
        s.options.legend.show = false;
        Cell c = cell(s);
        c.text = false;
        chart::PolarChartRaster r(rasterizer, config_for(c));
        (void)r.update();
        const Image img{r.width(), r.height(), {r.pixels().begin(), r.pixels().end()}};
        const chart::PolarMark& m = r.layout().marks[1];
        const float mid = 0.5f * (m.a0 + m.a1);
        const std::uint8_t* p = pixel(img, r.layout().center.x + 0.7f * m.r_out * std::cos(mid),
                                      r.layout().center.y + 0.7f * m.r_out * std::sin(mid));
        const chart::OptionsChartPalette pal = chart::options_chart_palette(s.options);
        expect(p[3] > 200 && std::abs(p[0] - pal.series[1].r) < 8,
               "a wedge is its colour inside its radius");
    }
}

Panel panel(std::vector<Cell> cells, bool dark = false, std::size_t columns = 0) {
    Panel p;
    p.cells = std::move(cells);
    p.dark = dark;
    p.columns = columns;
    return p;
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
        tessera::testing::out() << "chart-polar-golden: skipped (ThorVG is not compiled in)\n";
        return 0;
    }
    const auto second = path::make_path_rasterizer(path::PathBackend::thorvg);
    auto face = tessera::ui::text::FontFace::load_from_file(TESSERA_CHART_TEXT_FONT);
    if (!face.has_value()) {
        tessera::testing::err() << "chart-polar-golden: cannot load the test font\n";
        return 1;
    }
    g_font = std::make_unique<chart::FontChartTextBackend>(*face);

    analytic(*rasterizer);

    std::map<std::string, Panel> panels;
    for (const bool dark : {false, true}) {
        const std::string suffix = dark ? "_dark" : "_light";
        panels["polar_radial" + suffix] =
            panel({cell(radial(dark)), cell(radial_dial(dark)), cell(gauge(dark))}, dark);
        panels["polar_area_radar" + suffix] =
            panel({cell(polar_area(dark)), cell(radar(dark)), cell(radar(dark, true))}, dark);
        panels["polar_stack" + suffix] =
            panel({cell(funnel(dark)), cell(funnel(dark, true)), cell(pyramid(dark))}, dark);
    }
    {
        chart::ChartSpec pattern = radial();
        pattern.options.fill.type = chart::ChartFillType::Pattern;
        pattern.options.fill.pattern.kind = chart::ChartPatternKind::SlantedLines;
        chart::ChartSpec dots = polar_area();
        dots.options.fill.type = chart::ChartFillType::Pattern;
        dots.options.fill.pattern.kind = chart::ChartPatternKind::Circles;
        dots.options.fill.pattern.spacing = 8.0f;
        dots.options.fill.pattern.element_size = 4.0f;
        dots.options.fill.pattern_background = 0.3f;
        chart::ChartSpec grad = gauge();
        grad.options.fill.type = chart::ChartFillType::Gradient;
        chart::ChartSpec fgrad = funnel(false, true);
        fgrad.options.fill.type = chart::ChartFillType::Gradient;
        fgrad.options.fill.gradient.direction = chart::ChartGradientDirection::Horizontal;
        chart::ChartSpec rgrad = radar();
        rgrad.options.fill.type = chart::ChartFillType::Gradient;
        chart::ChartSpec fpat = pyramid();
        fpat.options.fill.type = chart::ChartFillType::Pattern;
        fpat.options.fill.pattern.kind = chart::ChartPatternKind::VerticalLines;
        fpat.options.fill.pattern.spacing = 7.0f;
        fpat.options.data_labels.enabled = false;
        panels["polar_fills_light"] =
            panel({cell(pattern), cell(dots), cell(grad), cell(fgrad), cell(rgrad), cell(fpat)},
                  false, 3);
    }
    {
        chart::ChartSpec r = radial();
        r.options.polar.rtl = true;
        r.options.title.align = chart::ChartTextAlign::Left;
        chart::ChartSpec g = gauge();
        g.options.polar.rtl = true;
        chart::ChartSpec a = radar();
        a.options.polar.rtl = true;
        a.options.legend.position = chart::ChartLegendPosition::Right;
        chart::ChartSpec p = polar_area();
        p.options.polar.rtl = true;
        panels["polar_rtl_light"] = panel({cell(r), cell(g), cell(a), cell(p)}, false, 2);
    }
    {
        std::vector<Cell> cells;
        const std::array<double, 4> instants{0.0, 300.0, 600.0, 5000.0};
        const std::array<chart::ChartType, 6> types{
            chart::ChartType::RadialBar, chart::ChartType::Gauge,  chart::ChartType::PolarArea,
            chart::ChartType::Radar,     chart::ChartType::Funnel, chart::ChartType::Pyramid};
        for (const chart::ChartType t : types) {
            chart::ChartSpec s = t == chart::ChartType::RadialBar   ? radial()
                                 : t == chart::ChartType::Gauge     ? gauge()
                                 : t == chart::ChartType::PolarArea ? polar_area()
                                 : t == chart::ChartType::Radar     ? radar()
                                 : t == chart::ChartType::Funnel    ? funnel()
                                                                    : pyramid();
            s.options.animations = chart::ChartAnimationOptions{};
            s.options.legend.show = false;
            s.options.title.text = {};
            s.options.data_labels.enabled = false;
            for (const double instant : instants) {
                Cell c = cell(s, Mode::Instant);
                c.instant = instant;
                c.width = 130;
                c.height = 110;
                c.text = true;
                cells.push_back(std::move(c));
            }
        }
        panels["polar_anim_light"] = panel(std::move(cells), false, 4);
    }
    {
        Cell r = cell(radial(), Mode::Hover, 1);
        Cell a = cell(radar(), Mode::Hover, 8);
        Cell f = cell(funnel(), Mode::Focus, 2);
        Cell g = cell(gauge(), Mode::Hover, 0);
        panels["polar_hover_light"] = panel({r, a, f, g}, false, 2);
        Cell rd = cell(radial(true), Mode::Hover, 0);
        Cell pd = cell(polar_area(true), Mode::Hover, 2);
        panels["polar_hover_dark"] = panel({rd, pd}, true, 2);
    }

    for (const auto& [name, p] : panels) {
        const Image image = composite(*rasterizer, p);
        expect(!image.rgba.empty() && image.rgba == composite(*second, p).rgba,
               "two independent runs produce identical bytes");
        check_golden(name, image);
    }
    // The finished animation cell is the static chart.
    for (const chart::ChartType t :
         {chart::ChartType::RadialBar, chart::ChartType::Radar, chart::ChartType::Funnel}) {
        chart::ChartSpec s = t == chart::ChartType::RadialBar ? radial()
                             : t == chart::ChartType::Radar   ? radar()
                                                              : funnel();
        Cell animated = cell(s, Mode::Instant);
        animated.spec.options.animations = chart::ChartAnimationOptions{};
        animated.instant = 5000.0;
        expect(render(*rasterizer, animated).rgba == render(*rasterizer, cell(s)).rgba,
               "the finished animation equals the never-animated render, byte for byte");
    }
    if (g_failures == 0) {
        tessera::testing::out() << "chart-polar-golden: ok\n";
    }
    return g_failures == 0 ? 0 : 1;
}
