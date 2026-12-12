// SPDX-License-Identifier: MIT
//
// Hover and selection states, annotations, the no-data and loading states, responsive rules, the
// animated options line and the spring easing (docs/design/chart-states.md, chart-annotations.md,
// chart-responsive.md, chart-apexcharts-parity.md sections 3, 5 and 6) through the ThorVG CPU
// rasterizer and the engine's real font (NotoSans from tests/fixtures/fonts), light and dark.
//
//  - analytic: a hovered bar is lighter than its neighbours' colour, an annotation image lands
//  where
//    it was placed, the loading skeleton pulses between two opacities;
//  - determinism: two independent runs produce identical bytes;
//  - golden: the panels below against tests/golden/baseline/chart_states/*.png, bit-exact.
//    Regenerate with `--update-goldens` on the reference host.
//
// With ThorVG compiled out the test prints "chart-states-golden: skipped" and CTest skips it.

#include "chart_fill_support.hpp"
#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/chart/chart_text_font.hpp"
#include "tessera/ui/chart/options_chart.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <stb_image.h>
#include <stb_image_write.h>

#ifndef TESSERA_CHART_STATES_GOLDEN_DIR
#error "TESSERA_CHART_STATES_GOLDEN_DIR must point at tests/golden/baseline/chart_states"
#endif
#ifndef TESSERA_CHART_TEXT_FONT
#error "TESSERA_CHART_TEXT_FONT must name the NotoSans test font"
#endif

namespace {

namespace chart = tessera::ui::chart;
namespace path = tessera::rendering::path;
using tessera::test::chart_fill::expect;
using tessera::test::chart_fill::g_failures;
using PointF = path::PointF;

constexpr std::uint32_t kW = 300;
constexpr std::uint32_t kH = 200;
constexpr std::uint32_t kMargin = 8;
constexpr std::array<std::uint8_t, 4> kLight{255, 255, 255, 255};
constexpr std::array<std::uint8_t, 4> kDark{18, 22, 30, 255};

bool update_goldens = false;
std::unique_ptr<chart::FontChartTextBackend> g_font;

using Action = std::function<void(chart::OptionsChartRaster&)>;

struct Cell {
    chart::ChartSpec spec;
    Action action; // runs after the first draw; empty leaves the chart as drawn
    std::uint32_t width = kW;
    std::uint32_t height = kH;
};

chart::ChartSpec themed(chart::ChartSpec s, bool dark) {
    s.options.theme.mode = dark ? chart::ChartThemeMode::Dark : chart::ChartThemeMode::Light;
    // Linear easing and round times: the instants below are exact fractions of a second.
    s.options.animations.enabled = true;
    s.options.animations.easing = {};
    s.options.animations.speed_ms = 1000.0;
    s.options.animations.gradually = false;
    s.options.animations.dynamic_speed_ms = 500.0;
    return s;
}

chart::ChartSpec quarters(chart::ChartType type, bool dark) {
    chart::ChartSpec s;
    s.type = type;
    s.options.xaxis.categories = {"Q1", "Q2", "Q3", "Q4", "Q5", "Q6"};
    s.series = {{"Revenue", {40, 15, 55, 30, 48, 36}, {}}, {"Cost", {25, 20, 35, 12, 28, 22}, {}}};
    return themed(s, dark);
}

chart::ChartSpec scatter(bool dark) {
    chart::ChartSpec s;
    s.type = chart::ChartType::Scatter;
    s.series = {{"A", {}, {{1, 2.5}, {2, 5}, {3, 3.5}, {4, 7}, {5, 6}}},
                {"B", {}, {{1.5, 6}, {2.5, 1.5}, {3.5, 5}, {4.5, 2}}}};
    return themed(s, dark);
}

void settle(chart::OptionsChartRaster& r) {
    (void)r.update();
    (void)r.advance(5000.0);
    (void)r.update();
}

path::PointF bar_centre(const chart::OptionsChartRaster& r, std::size_t series,
                        std::size_t category) {
    for (const chart::ChartBarRect& b : r.scene().bars) {
        if (b.series == series && b.category == category) {
            return {b.rect.x + b.rect.width * 0.5f, b.rect.y + b.rect.height * 0.5f};
        }
    }
    return {};
}

Action settle_then(std::function<void(chart::OptionsChartRaster&)> act) {
    return [act = std::move(act)](chart::OptionsChartRaster& r) {
        settle(r);
        act(r);
        (void)r.advance(1000.0);
    };
}

// A 24 x 24 gradient with a transparent corner, the stand-in for a decoded logo.
std::shared_ptr<const chart::ChartAnnotationBitmap> gradient_image() {
    auto b = std::make_shared<chart::ChartAnnotationBitmap>();
    b->width = 24;
    b->height = 24;
    b->rgba.resize(24U * 24U * 4U);
    for (std::uint32_t y = 0; y < 24; ++y) {
        for (std::uint32_t x = 0; x < 24; ++x) {
            std::uint8_t* p = b->rgba.data() + (y * 24U + x) * 4U;
            p[0] = static_cast<std::uint8_t>(40 + x * 8);
            p[1] = static_cast<std::uint8_t>(200 - y * 6);
            p[2] = static_cast<std::uint8_t>(120 + y * 5);
            p[3] = (x + y > 40) ? 0 : 255;
        }
    }
    return b;
}

chart::ChartLineAnnotation y_line(double at, const char* label, bool dashed) {
    chart::ChartLineAnnotation l;
    l.at = at;
    l.label.text = label;
    if (dashed) {
        l.dash_array = {6.0f, 4.0f};
    }
    return l;
}

chart::ChartBandAnnotation band(double from, double to, const char* label) {
    chart::ChartBandAnnotation b;
    b.from = from;
    b.to = to;
    b.label.text = label;
    b.label.align = chart::ChartAnnotationAlign::Start;
    return b;
}

struct Frame {
    std::vector<std::uint8_t> pixels;
    bool ok = false;
};

Frame render(path::PathRasterizer& rasterizer, const Cell& cell) {
    chart::OptionsChartConfig config;
    config.width = cell.width;
    config.height = cell.height;
    config.spec = cell.spec;
    config.text = {g_font.get(), 1.0f};
    chart::OptionsChartRaster raster(rasterizer, config);
    (void)raster.update();
    if (cell.action) {
        cell.action(raster);
    }
    const auto update = raster.update();
    Frame frame;
    frame.ok = !update.failed;
    frame.pixels.assign(raster.pixels().begin(), raster.pixels().end());
    return frame;
}

struct Panel {
    std::vector<Cell> cells;
    bool dark = false;
    [[nodiscard]] std::uint32_t width() const {
        std::uint32_t w = kMargin;
        for (const Cell& c : cells) {
            w += c.width + kMargin;
        }
        return w;
    }
    [[nodiscard]] std::uint32_t height() const {
        std::uint32_t h = 0;
        for (const Cell& c : cells) {
            h = std::max(h, c.height);
        }
        return h + 2 * kMargin;
    }
    [[nodiscard]] const std::array<std::uint8_t, 4>& background() const {
        return dark ? kDark : kLight;
    }
};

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
    std::vector<std::uint8_t> image(static_cast<std::size_t>(panel.width()) * panel.height() * 4U);
    for (std::size_t i = 0; i < image.size(); i += 4) {
        std::copy(panel.background().begin(), panel.background().end(),
                  image.begin() + static_cast<std::ptrdiff_t>(i));
    }
    std::uint32_t x0 = kMargin;
    for (const Cell& cell : panel.cells) {
        const Frame frame = render(rasterizer, cell);
        expect(frame.ok, "the chart draws");
        if (!frame.ok) {
            return {};
        }
        for (std::uint32_t y = 0; y < cell.height; ++y) {
            for (std::uint32_t x = 0; x < cell.width; ++x) {
                blend(image, panel.width(), x0 + x, kMargin + y,
                      frame.pixels.data() + (static_cast<std::size_t>(y) * cell.width + x) * 4U);
            }
        }
        x0 += cell.width + kMargin;
    }
    return image;
}

void check_golden(const std::string& name, const std::vector<std::uint8_t>& pixels,
                  const Panel& panel) {
    const std::filesystem::path baseline =
        std::filesystem::path(TESSERA_CHART_STATES_GOLDEN_DIR) / (name + ".png");
    if (update_goldens) {
        std::error_code error;
        std::filesystem::create_directories(baseline.parent_path(), error);
        const int wrote = stbi_write_png(baseline.string().c_str(), static_cast<int>(panel.width()),
                                         static_cast<int>(panel.height()), 4, pixels.data(),
                                         static_cast<int>(panel.width()) * 4);
        tessera::testing::out() << "chart-states-golden: wrote " << baseline.string() << "\n";
        expect(wrote != 0, "baseline written");
        return;
    }
    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc* decoded =
        stbi_load(baseline.string().c_str(), &width, &height, &channels, STBI_rgb_alpha);
    if (decoded == nullptr) {
        expect(false, ("cannot read baseline " + baseline.string()).c_str());
        return;
    }
    const std::vector<std::uint8_t> expected(
        decoded, decoded + static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    stbi_image_free(decoded);
    // The animated line is drawn through ThorVG's stroker, which is not bit-stable across CPUs (FMA
    // / vector width): CI differed from the reference host by 5 pixels, so that panel is compared
    // within a small per-channel tolerance and every other panel stays bit-exact.
    const std::uint32_t tolerance = name == "anim_line_light" ? 24 : 0;
    const auto diff = tessera::rendering::golden::compare_rgba(
        {panel.width(), panel.height()}, pixels,
        {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)}, expected,
        tolerance);
    expect(diff.mismatched == 0 && !diff.size_mismatch,
           (name + " matches the baseline (" + std::to_string(diff.mismatched) + " pixels differ)")
               .c_str());
}

bool is_color(const std::uint8_t* p, const path::Rgba8& c) {
    return p[0] == c.r && p[1] == c.g && p[2] == c.b && p[3] == c.a;
}

void analytic(path::PathRasterizer& rasterizer) {
    // A hovered bar is lightened; the same bar unhovered is the series colour.
    chart::ChartSpec spec = quarters(chart::ChartType::Bar, false);
    spec.options.states.hover = {chart::ChartStateFilter::Lighten, 0.4f, 0.4f};
    chart::OptionsChartConfig config;
    config.width = kW;
    config.height = kH;
    config.spec = spec;
    chart::OptionsChartRaster raster(rasterizer, config);
    settle(raster);
    const path::PointF p = bar_centre(raster, 0, 2);
    const auto at = [&](const chart::OptionsChartRaster& r, const path::PointF& q) {
        return r.pixels().data() +
               (static_cast<std::size_t>(q.y) * kW + static_cast<std::size_t>(q.x)) * 4U;
    };
    const path::Rgba8 base = chart::options_chart_palette(spec.options).series[0];
    expect(is_color(at(raster, p), base), "an unhovered bar is exactly the series colour");
    (void)raster.set_hover_point(p);
    (void)raster.advance(1000.0);
    (void)raster.update();
    expect(is_color(at(raster, p), chart::chart_apply_tint(base, 0.4f)),
           "the hovered bar is the lightened colour");

    // An annotation image lands where it was placed.
    chart::ChartSpec marked = quarters(chart::ChartType::Bar, false);
    chart::ChartImageAnnotation image;
    image.x = 10.0f;
    image.y = 10.0f;
    image.width = 24.0f;
    image.height = 24.0f;
    image.bitmap = gradient_image();
    marked.options.annotations.images = {image};
    config.spec = marked;
    chart::OptionsChartRaster with_image(rasterizer, config);
    settle(with_image);
    const std::uint8_t* px = with_image.pixels().data() + (12 * kW + 12) * 4U;
    expect(px[3] == 255 && px[0] < 100, "the image is composited at its position");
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
        tessera::testing::out() << "chart-states-golden: skipped (ThorVG is not compiled in)\n";
        return 0;
    }
    const auto second = path::make_path_rasterizer(path::PathBackend::thorvg);
    auto face = tessera::ui::text::FontFace::load_from_file(TESSERA_CHART_TEXT_FONT);
    if (!face.has_value()) {
        tessera::testing::err() << "chart-states-golden: cannot load the test font\n";
        return 1;
    }
    g_font = std::make_unique<chart::FontChartTextBackend>(*face);
    analytic(*rasterizer);

    std::map<std::string, Panel> panels;
    for (const bool dark : {false, true}) {
        const std::string suffix = dark ? "_dark" : "_light";

        chart::ChartSpec hover_bar = quarters(chart::ChartType::Bar, dark);
        hover_bar.options.states.hover = {chart::ChartStateFilter::Lighten, 0.25f, 0.45f};
        chart::ChartSpec selected = quarters(chart::ChartType::Bar, dark);
        selected.options.states.active = {chart::ChartStateFilter::Darken, 0.25f, 0.5f};
        selected.options.states.allow_multiple_selection = true;
        chart::ChartSpec hover_line = quarters(chart::ChartType::Line, dark);
        hover_line.options.states.hover = {chart::ChartStateFilter::Lighten, 0.2f, 0.35f};
        hover_line.options.stroke.width = 2.5f;
        chart::ChartSpec highlight = quarters(chart::ChartType::Bar, dark);
        panels["states" + suffix] = {{{hover_bar, settle_then([](chart::OptionsChartRaster& r) {
                                           (void)r.set_hover_point(bar_centre(r, 0, 2));
                                       })},
                                      {selected, settle_then([](chart::OptionsChartRaster& r) {
                                           (void)r.toggle_select_point(bar_centre(r, 0, 1));
                                           (void)r.toggle_select_point(bar_centre(r, 1, 4));
                                       })},
                                      {hover_line, settle_then([](chart::OptionsChartRaster& r) {
                                           (void)r.set_hover_point(r.scene().line_points[0][3]);
                                       })},
                                      {highlight, settle_then([](chart::OptionsChartRaster& r) {
                                           (void)r.set_series_highlight(1);
                                       })}},
                                     dark};

        chart::ChartSpec bar_notes = quarters(chart::ChartType::Bar, dark);
        bar_notes.options.annotations.y_lines = {y_line(45.0, "Target 45", true)};
        bar_notes.options.annotations.y_bands = {band(0.0, 15.0, "Floor")};
        chart::ChartLineAnnotation launch;
        launch.category = "Q4";
        launch.label.text = "Launch";
        launch.label.align = chart::ChartAnnotationAlign::Start;
        bar_notes.options.annotations.x_lines = {launch};
        chart::ChartSpec line_notes = quarters(chart::ChartType::Line, dark);
        line_notes.options.markers.size = 3.0f;
        chart::ChartBandAnnotation campaign;
        campaign.from = 3.0;
        campaign.to = 5.0;
        campaign.label.text = "Campaign";
        campaign.label.align = chart::ChartAnnotationAlign::Start;
        line_notes.options.annotations.x_bands = {campaign};
        chart::ChartPointAnnotation peak;
        peak.category = "Q3";
        peak.y = 55.0;
        peak.label.text = "Peak 55";
        peak.size = 5.0f;
        line_notes.options.annotations.points = {peak};
        chart::ChartTextAnnotation note;
        note.text = "Record quarter";
        note.x = 40.0f;
        note.y = 36.0f;
        note.font_size = 12.0f;
        line_notes.options.annotations.texts = {note};
        chart::ChartSpec scatter_notes = scatter(dark);
        scatter_notes.options.annotations.y_lines = {y_line(4.0, "Limit", false)};
        scatter_notes.options.annotations.x_bands = {[] {
            chart::ChartBandAnnotation b;
            b.from = 2.0;
            b.to = 3.0;
            b.label.text = "Window";
            b.label.align = chart::ChartAnnotationAlign::Start;
            return b;
        }()};
        chart::ChartPointAnnotation outlier;
        outlier.x = 4.0;
        outlier.y = 7.0;
        outlier.label.text = "Outlier";
        outlier.shape = chart::ChartMarkerShape::Diamond;
        scatter_notes.options.annotations.points = {outlier};
        chart::ChartSpec area_notes = quarters(chart::ChartType::Area, dark);
        chart::ChartImageAnnotation logo;
        logo.x = 40.0f;
        logo.y = 24.0f;
        logo.width = 24.0f;
        logo.height = 24.0f;
        logo.bitmap = gradient_image();
        logo.alt = "Logo";
        area_notes.options.annotations.images = {logo};
        area_notes.options.annotations.y_lines = {y_line(30.0, "Average", true)};
        panels["annotations" + suffix] = {{{bar_notes, settle},
                                           {line_notes, settle},
                                           {scatter_notes, settle},
                                           {area_notes, settle}},
                                          dark};

        chart::ChartSpec none;
        none.type = chart::ChartType::Bar;
        none.options.no_data.enabled = true;
        none = themed(none, dark);
        chart::ChartSpec loading_bar = quarters(chart::ChartType::Bar, dark);
        loading_bar.options.loading.enabled = true;
        chart::ChartSpec loading_line = quarters(chart::ChartType::Line, dark);
        loading_line.options.loading.enabled = true;
        loading_line.options.loading.text = "Fetching";
        panels["empty" + suffix] = {
            {{none, {}},
             {loading_bar, [](chart::OptionsChartRaster& r) { (void)r.advance(300.0); }},
             {loading_line, [](chart::OptionsChartRaster& r) { (void)r.advance(600.0); }}},
            dark};

        chart::ChartSpec resp = quarters(chart::ChartType::Bar, dark);
        resp.options.title.text = "Revenue";
        resp.options.data_labels.enabled = true;
        resp.options.xaxis.title.text = "Quarter";
        chart::ChartResponsiveRule medium;
        medium.max_width = 420.0f;
        medium.apply.data_labels_enabled = false;
        medium.apply.font_scale = 0.9f;
        chart::ChartResponsiveRule compact;
        compact.max_width = 280.0f;
        compact.apply.legend_show = false;
        compact.apply.title_show = false;
        compact.apply.x_title_show = false;
        compact.apply.y_tick_amount = 3;
        resp.options.responsive = {medium, compact};
        panels["responsive" + suffix] = {
            {{resp, settle, 480, kH}, {resp, settle, 360, kH}, {resp, settle, 240, kH}}, dark};
    }

    chart::ChartSpec line_anim = quarters(chart::ChartType::Line, false);
    line_anim.options.markers.size = 3.0f;
    chart::ChartSpec area_anim = quarters(chart::ChartType::Area, false);
    Panel reveal;
    for (const double ms : {250.0, 500.0, 750.0}) {
        reveal.cells.push_back(
            {line_anim, [ms](chart::OptionsChartRaster& r) { (void)r.advance(ms); }});
    }
    reveal.cells.push_back(
        {area_anim, [](chart::OptionsChartRaster& r) { (void)r.advance(600.0); }});
    reveal.cells.push_back({line_anim, settle});
    panels["anim_line_light"] = reveal;

    chart::ChartSpec spring = quarters(chart::ChartType::Bar, false);
    spring.options.animations.spring = true;
    spring.options.animations.spring_damping = 0.35f;
    Panel springs;
    for (const double ms : {300.0, 450.0, 600.0, 1000.0}) {
        springs.cells.push_back(
            {spring, [ms](chart::OptionsChartRaster& r) { (void)r.advance(ms); }});
    }
    panels["anim_spring_bar_light"] = springs;

    for (const auto& [name, panel] : panels) {
        const auto image = composite(*rasterizer, panel);
        expect(!image.empty() && image == composite(*second, panel),
               "two independent runs produce identical bytes");
        check_golden(name, image, panel);
    }
    if (g_failures == 0) {
        tessera::testing::out() << "chart-states-golden: ok\n";
    }
    return g_failures == 0 ? 0 : 1;
}
