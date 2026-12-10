// SPDX-License-Identifier: MIT
//
// The chart interaction overlay (docs/design/chart-interaction.md section 8) through the ThorVG CPU
// rasterizer and the engine's real font (HarfBuzz shaping, FreeType glyphs, NotoSans from
// tests/fixtures/fonts), driven the way a host drives it: a ChartInteraction controller feeds an
// OptionsChartRaster its effective spec and its overlay model.
//
//  - analytic: an overlay changes pixels, and clearing it gives back the chart without overlay
//    byte for byte (the overlay is a layer, never a side effect); a hidden series leaves the marks
//    and stays in the legend;
//  - determinism: two independent runs produce identical bytes;
//  - golden: the panels below against tests/golden/baseline/chart_overlay/*.png, bit-exact, light
//    and dark. Regenerate with `--update-goldens` on the reference host.
//
// With ThorVG compiled out the test prints "chart-overlay-golden: skipped" and CTest skips it.

#include "tessera/testing/err_stream.hpp"
#include "chart_fill_support.hpp"
#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/ui/chart/chart_interaction.hpp"
#include "tessera/ui/chart/chart_overlay.hpp"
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

#ifndef TESSERA_CHART_OVERLAY_GOLDEN_DIR
#error "TESSERA_CHART_OVERLAY_GOLDEN_DIR must point at tests/golden/baseline/chart_overlay"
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

constexpr std::uint32_t kW = 360;
constexpr std::uint32_t kH = 240;
constexpr std::uint32_t kMargin = 8;
constexpr std::array<std::uint8_t, 4> kLight{255, 255, 255, 255};
constexpr std::array<std::uint8_t, 4> kDark{18, 22, 30, 255};

bool update_goldens = false;
std::unique_ptr<chart::FontChartTextBackend> g_font;

// What a host does to the controller before the frame is drawn.
struct Stage {
    chart::ChartInteraction& in;
    chart::OptionsChartRaster& raster;
    [[nodiscard]] const chart::OptionsChartScene& scene() const {
        return raster.scene();
    }
    [[nodiscard]] PointF plot_at(float fx, float fy) const {
        const auto& p = scene().plot;
        return {p.x + p.width * fx, p.y + p.height * fy};
    }
};
using Action = std::function<void(Stage&)>;

struct Cell {
    chart::ChartSpec spec;
    Action action; // empty: the plain chart
};

chart::ChartSpec themed(chart::ChartSpec s, bool dark) {
    s.options.theme.mode = dark ? chart::ChartThemeMode::Dark : chart::ChartThemeMode::Light;
    s.options.animations.enabled = false; // the end state: goldens do not depend on dt
    s.options.zoom.enabled = true;
    s.options.selection.enabled = true;
    return s;
}

chart::ChartSpec quarters(chart::ChartType type, bool dark) {
    chart::ChartSpec s;
    s.type = type;
    s.options.xaxis.categories = {"Q1", "Q2", "Q3", "Q4", "Q5", "Q6"};
    s.series = {{"Revenue", {40, 15, 55, 30, 48, 36}, {}}, {"Cost", {25, 20, 35, 12, 28, 22}, {}}};
    s.options.tooltip.shared = true;
    s.options.title.text = "Quarterly results";
    return themed(s, dark);
}

chart::ChartSpec scatter(bool dark) {
    chart::ChartSpec s;
    s.type = chart::ChartType::Scatter;
    s.series = {{"A", {}, {{1, 2.5, 0}, {2, 5, 0}, {3, 3.5, 0}, {4, 7, 0}, {5, 6, 0}}},
                {"B", {}, {{1.5, 6, 0}, {2.5, 1.5, 0}, {3.5, 5, 0}, {4.5, 2, 0}}}};
    s.options.xaxis.title.text = "Dose";
    s.options.yaxis.title.text = "Response";
    return themed(s, dark);
}

// Runs the controller-to-raster loop of a host frame until nothing is dirty.
void settle(chart::ChartInteraction& in, chart::OptionsChartRaster& raster) {
    for (int i = 0; i < 4; ++i) {
        if (in.consume_dirty()) {
            (void)raster.set_spec(in.effective_spec());
        }
        (void)raster.set_overlay(in.overlay_model());
        (void)raster.update();
        in.set_drawn(&raster.spec(), &raster.scene());
    }
    (void)raster.set_overlay(in.overlay_model());
}

struct Frame {
    std::vector<std::uint8_t> pixels;
    std::vector<std::uint8_t> without_overlay;
    bool ok = false;
};

Frame render(path::PathRasterizer& rasterizer, const Cell& cell) {
    chart::OptionsChartConfig config;
    config.width = kW;
    config.height = kH;
    config.spec = cell.spec;
    config.text = {g_font.get(), 1.0f};
    chart::ChartInteraction in(cell.spec);
    in.set_text_context(config.text);
    config.spec = in.effective_spec();
    chart::OptionsChartRaster raster(rasterizer, config);
    (void)raster.update();
    in.set_drawn(&raster.spec(), &raster.scene());
    Stage stage{in, raster};
    if (cell.action) {
        cell.action(stage);
    }
    settle(in, raster);
    const auto update = raster.update();
    Frame frame;
    frame.ok = !update.failed;
    frame.pixels.assign(raster.pixels().begin(), raster.pixels().end());
    // The same chart with the overlay cleared: the layer must leave no trace.
    (void)raster.set_overlay({});
    (void)raster.update();
    frame.without_overlay.assign(raster.pixels().begin(), raster.pixels().end());
    return frame;
}

struct Panel {
    std::vector<Cell> cells;
    bool dark = false;
    [[nodiscard]] std::uint32_t width() const {
        return kMargin + static_cast<std::uint32_t>(cells.size()) * (kW + kMargin);
    }
    [[nodiscard]] static std::uint32_t height() {
        return kH + 2 * kMargin;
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

std::vector<std::uint8_t> composite(path::PathRasterizer& rasterizer, const Panel& panel,
                                    std::vector<Frame>* frames = nullptr) {
    const std::uint32_t pw = panel.width();
    std::vector<std::uint8_t> image(static_cast<std::size_t>(pw) * Panel::height() * 4U);
    const auto& bg = panel.dark ? kDark : kLight;
    for (std::size_t i = 0; i < image.size(); i += 4) {
        std::copy(bg.begin(), bg.end(), image.begin() + static_cast<std::ptrdiff_t>(i));
    }
    std::uint32_t x0 = kMargin;
    for (const Cell& cell : panel.cells) {
        Frame frame = render(rasterizer, cell);
        if (!frame.ok) {
            expect(false, "the overlay frame draws");
            return {};
        }
        for (std::uint32_t y = 0; y < kH; ++y) {
            for (std::uint32_t x = 0; x < kW; ++x) {
                blend(image, pw, x0 + x, kMargin + y,
                      frame.pixels.data() + (static_cast<std::size_t>(y) * kW + x) * 4U);
            }
        }
        x0 += kW + kMargin;
        if (frames != nullptr) {
            frames->push_back(std::move(frame));
        }
    }
    return image;
}

bool check_golden(const std::string& name, const std::vector<std::uint8_t>& pixels,
                  const Panel& panel) {
    const std::filesystem::path baseline =
        std::filesystem::path(TESSERA_CHART_OVERLAY_GOLDEN_DIR) / (name + ".png");
    if (update_goldens) {
        std::error_code error;
        std::filesystem::create_directories(baseline.parent_path(), error);
        const int wrote = stbi_write_png(baseline.string().c_str(), static_cast<int>(panel.width()),
                                         static_cast<int>(Panel::height()), 4, pixels.data(),
                                         static_cast<int>(panel.width()) * 4);
        tessera::testing::out() << "chart-overlay-golden: wrote " << baseline.string() << "\n";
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
        {panel.width(), Panel::height()}, pixels,
        {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)}, expected, 0);
    const bool same = diff.mismatched == 0 && !diff.size_mismatch;
    expect(same, (name + " matches the baseline bit-exactly").c_str());
    return same;
}

// --- stages -------------------------------------------------------------------------------------

Action hover(float fx, float fy) {
    return [=](Stage& s) { (void)s.in.pointer_move(s.plot_at(fx, fy)); };
}

Action hover_point(std::size_t series, std::size_t index) {
    return [=](Stage& s) { (void)s.in.pointer_move(s.scene().line_points[series][index]); };
}

Action hover_mark(std::size_t mark) {
    return [=](Stage& s) { (void)s.in.pointer_move(s.scene().marks[mark].center); };
}

Action zoomed_over_reset() {
    return [](Stage& s) {
        (void)s.in.wheel(s.plot_at(0.5f, 0.5f), 3.0);
        settle(s.in, s.raster);
        const auto box =
            chart::chart_reset_button_rect(s.raster.spec(), s.scene(), {g_font.get(), 1.0f});
        (void)s.in.pointer_move({box.x + box.width * 0.5f, box.y + box.height * 0.5f});
    };
}

Action hide_series(std::size_t series, bool then_hover_other) {
    return [=](Stage& s) {
        (void)s.in.legend_click(series);
        settle(s.in, s.raster);
        if (then_hover_other) {
            (void)s.in.pointer_move(s.plot_at(0.35f, 0.5f));
        }
    };
}

Action hover_legend(std::size_t entry) {
    return [=](Stage& s) {
        const auto& r = s.scene().text.legend_hits[entry].rect;
        (void)s.in.pointer_move({r.x + r.width * 0.5f, r.y + r.height * 0.5f});
    };
}

Action brush() {
    return [](Stage& s) {
        s.in.set_drag_mode(chart::ChartDragMode::Select);
        (void)s.in.drag_begin(s.plot_at(0.3f, 0.5f));
        (void)s.in.drag_move(s.plot_at(0.7f, 0.5f));
        (void)s.in.drag_end(s.plot_at(0.7f, 0.5f));
    };
}

void analytic(path::PathRasterizer& rasterizer) {
    const Cell plain{quarters(chart::ChartType::Bar, false), {}};
    const Cell tip{quarters(chart::ChartType::Bar, false), hover(0.4f, 0.5f)};
    const Frame a = render(rasterizer, plain);
    const Frame b = render(rasterizer, tip);
    expect(a.ok && b.ok && a.pixels != b.pixels, "a hovered chart differs from the plain one");
    expect(b.without_overlay == a.pixels,
           "clearing the overlay gives back the plain chart byte for byte");

    const Cell hidden{quarters(chart::ChartType::Bar, false), hide_series(0, false)};
    const Frame h = render(rasterizer, hidden);
    expect(h.ok && h.pixels != a.pixels, "hiding a series redraws the chart");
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
        tessera::testing::out() << "chart-overlay-golden: skipped (ThorVG is not compiled in)\n";
        return 0;
    }
    const auto second = path::make_path_rasterizer(path::PathBackend::thorvg);
    auto face = tessera::ui::text::FontFace::load_from_file(TESSERA_CHART_TEXT_FONT);
    if (!face.has_value()) {
        tessera::testing::err() << "chart-overlay-golden: cannot load the test font\n";
        return 1;
    }
    g_font = std::make_unique<chart::FontChartTextBackend>(*face);
    analytic(*rasterizer);

    std::map<std::string, Panel> panels;
    for (const bool dark : {false, true}) {
        const std::string suffix = dark ? "_dark" : "_light";
        panels["tooltips" + suffix] = {
            {{quarters(chart::ChartType::Bar, dark), hover(0.4f, 0.5f)},
             {quarters(chart::ChartType::Line, dark), hover_point(0, 3)},
             {scatter(dark), hover_mark(3)},
             {quarters(chart::ChartType::Bar, dark), zoomed_over_reset()}},
            dark};
        panels["legend" + suffix] = {
            {{quarters(chart::ChartType::Bar, dark), hide_series(0, false)},
             {quarters(chart::ChartType::Bar, dark), hover_legend(1)},
             {quarters(chart::ChartType::Line, dark), hide_series(1, true)}},
            dark};
        panels["brush" + suffix] = {{{quarters(chart::ChartType::Bar, dark), brush()},
                                     {quarters(chart::ChartType::Line, dark), brush()}},
                                    dark};
    }
    for (const auto& [name, panel] : panels) {
        const auto image = composite(*rasterizer, panel);
        expect(!image.empty() && image == composite(*second, panel),
               "two independent runs produce identical bytes");
        check_golden(name, image, panel);
    }
    if (g_failures == 0) {
        tessera::testing::out() << "chart-overlay-golden: ok\n";
    }
    return g_failures == 0 ? 0 : 1;
}
