// SPDX-License-Identifier: MIT
//
// Axes and composition on the options chart (docs/design/chart-axes-composition.md) through the
// ThorVG CPU rasterizer and the engine's real font (NotoSans from tests/fixtures/fonts):
//
//  - analytic: the right axis' labels sit outside the plot, a finished animation equals the static
//    render, a brush overview and its detail chart show the same window, two runs are identical;
//  - golden: the panels below against tests/golden/baseline/chart_axes/*.png, bit-exact, light and
//    dark. Regenerate with `--update-goldens` on the reference host.
//
// The text is part of the retained chart image, so a hosted surface shows exactly these pixels.
// With ThorVG compiled out the test prints "chart-axes-golden: skipped" and CTest skips it.

#include "chart_axes_golden_specs.hpp"
#include "chart_fill_support.hpp"
#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/chart/chart_interaction.hpp"
#include "tessera/ui/chart/chart_sync.hpp"
#include "tessera/ui/chart/chart_text_font.hpp"
#include "tessera/ui/chart/chart_tooltip.hpp"
#include "tessera/ui/chart/options_chart.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <stb_image.h>
#include <stb_image_write.h>

#ifndef TESSERA_CHART_AXES_GOLDEN_DIR
#error "TESSERA_CHART_AXES_GOLDEN_DIR must point at tests/golden/baseline/chart_axes"
#endif
#ifndef TESSERA_CHART_TEXT_FONT
#error "TESSERA_CHART_TEXT_FONT must name the NotoSans test font"
#endif

namespace {

namespace chart = tessera::ui::chart;
namespace path = tessera::rendering::path;
using tessera::test::chart_fill::expect;
using tessera::test::chart_fill::g_failures;

constexpr std::uint32_t kMargin = 8;
constexpr std::array<std::uint8_t, 4> kLight{255, 255, 255, 255};
constexpr std::array<std::uint8_t, 4> kDark{18, 22, 30, 255};

bool update_goldens = false;
std::unique_ptr<chart::FontChartTextBackend> g_font;

// One chart of a panel. `prepare` runs after the first update (overlays, hover); an animation cell
// draws its spec, waits for the reveal to end, optionally switches to `then`, advances by
// `advance_ms` and draws that frame.
struct Cell {
    chart::ChartSpec spec;
    std::uint32_t w = 360;
    std::uint32_t h = 240;
    std::optional<double> advance_ms = std::nullopt;
    std::optional<chart::ChartSpec> then = std::nullopt;
    std::function<void(chart::OptionsChartRaster&)> prepare = {};
};

struct Panel {
    std::vector<Cell> cells; // left to right, or top to bottom when `vertical`
    bool dark = false;
    bool vertical = false;
    [[nodiscard]] std::uint32_t width() const {
        std::uint32_t w = vertical ? 0 : kMargin;
        for (const Cell& c : cells) {
            w = vertical ? std::max(w, c.w) : w + c.w + kMargin;
        }
        return vertical ? w + 2 * kMargin : w;
    }
    [[nodiscard]] std::uint32_t height() const {
        std::uint32_t h = vertical ? kMargin : 0;
        for (const Cell& c : cells) {
            h = vertical ? h + c.h + kMargin : std::max(h, c.h);
        }
        return vertical ? h : h + 2 * kMargin;
    }
};

using namespace chart_axes_specs;

// A pointer at `fx`, `fy` of the plot (fractions from the left and the top) as the overlay.
std::function<void(chart::OptionsChartRaster&)> hover_at(double fx, double fy) {
    return [fx, fy](chart::OptionsChartRaster& r) {
        const auto& plot = r.scene().plot;
        const path::PointF pointer{plot.x + static_cast<float>(fx) * plot.width,
                                   plot.y + static_cast<float>(fy) * plot.height};
        chart::ChartOverlayModel model;
        model.tooltip = chart::build_chart_tooltip(r.spec(), r.scene(), pointer);
        (void)r.set_overlay(model);
    };
}

chart::OptionsChartConfig config_for(const Cell& cell, bool animated) {
    chart::OptionsChartConfig c;
    c.width = cell.w;
    c.height = cell.h;
    c.spec = cell.spec;
    if (!animated) {
        c.spec.options.animations = chart::chart_animations_off();
    }
    c.text = {g_font.get(), 1.0f};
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

// The pixels of one cell: static, or the animation frame the cell asks for.
bool draw_cell(path::PathRasterizer& rasterizer, const Cell& cell, std::vector<std::uint8_t>& out) {
    const bool animated = cell.advance_ms.has_value();
    chart::OptionsChartRaster raster(rasterizer, config_for(cell, animated));
    if (raster.update().failed) {
        return false;
    }
    if (animated) {
        if (cell.then) {
            (void)raster.advance(10000.0);
            (void)raster.update();
            chart::ChartSpec next = *cell.then;
            next.options.animations = raster.spec().options.animations;
            if (!raster.set_spec(next) || raster.update().failed) {
                return false;
            }
        }
        (void)raster.advance(*cell.advance_ms);
        if (raster.update().failed) {
            return false;
        }
    }
    if (cell.prepare) {
        cell.prepare(raster);
        if (raster.update().failed) {
            return false;
        }
    }
    out.assign(raster.pixels().begin(), raster.pixels().end());
    return true;
}

std::vector<std::uint8_t> composite(path::PathRasterizer& rasterizer, const Panel& panel) {
    const std::uint32_t pw = panel.width();
    std::vector<std::uint8_t> image(static_cast<std::size_t>(pw) * panel.height() * 4U);
    const auto& bg = panel.dark ? kDark : kLight;
    for (std::size_t i = 0; i < image.size(); i += 4) {
        std::copy(bg.begin(), bg.end(), image.begin() + static_cast<std::ptrdiff_t>(i));
    }
    std::uint32_t x0 = kMargin;
    std::uint32_t y0 = kMargin;
    for (const Cell& cell : panel.cells) {
        std::vector<std::uint8_t> pixels;
        if (!draw_cell(rasterizer, cell, pixels)) {
            expect(false, "a panel chart draws");
            return {};
        }
        for (std::uint32_t y = 0; y < cell.h; ++y) {
            for (std::uint32_t x = 0; x < cell.w; ++x) {
                blend(image, pw, x0 + x, y0 + y,
                      pixels.data() + (static_cast<std::size_t>(y) * cell.w + x) * 4U);
            }
        }
        if (panel.vertical) {
            y0 += cell.h + kMargin;
        } else {
            x0 += cell.w + kMargin;
        }
    }
    return image;
}

bool check_golden(const std::string& name, const std::vector<std::uint8_t>& pixels,
                  const Panel& panel) {
    const std::filesystem::path baseline =
        std::filesystem::path(TESSERA_CHART_AXES_GOLDEN_DIR) / (name + ".png");
    if (update_goldens) {
        std::error_code error;
        std::filesystem::create_directories(baseline.parent_path(), error);
        const int wrote = stbi_write_png(baseline.string().c_str(), static_cast<int>(panel.width()),
                                         static_cast<int>(panel.height()), 4, pixels.data(),
                                         static_cast<int>(panel.width()) * 4);
        tessera::testing::out() << "chart-axes-golden: wrote " << baseline.string() << "\n";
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

// Ink (alpha above zero) in a rectangle of a chart image.
std::size_t ink_in(const std::vector<std::uint8_t>& px, std::uint32_t w, std::uint32_t x0,
                   std::uint32_t y0, std::uint32_t x1, std::uint32_t y1) {
    std::size_t n = 0;
    for (std::uint32_t y = y0; y < y1; ++y) {
        for (std::uint32_t x = x0; x < x1; ++x) {
            n += px[(static_cast<std::size_t>(y) * w + x) * 4U + 3] > 0 ? 1 : 0;
        }
    }
    return n;
}

void analytic(path::PathRasterizer& rasterizer) {
    // The right axis of the mixed chart puts text and a rule outside the plot.
    Cell mixed{combo(false)};
    std::vector<std::uint8_t> with;
    expect(draw_cell(rasterizer, mixed, with), "the mixed chart draws");
    chart::OptionsChartRaster probe(rasterizer, config_for(mixed, false));
    (void)probe.update();
    const auto plot = probe.scene().plot;
    const auto right = static_cast<std::uint32_t>(plot.right()) + 2;
    expect(ink_in(with, mixed.w, right, static_cast<std::uint32_t>(plot.y), mixed.w,
                  static_cast<std::uint32_t>(plot.bottom())) > 150,
           "the second axis draws its labels and title right of the plot");
    Cell single{combo(false)};
    single.spec.options.extra_yaxes.clear();
    single.spec.series[1].y_axis = 0;
    single.spec.options.yaxis.title.text.clear();
    std::vector<std::uint8_t> without;
    expect(draw_cell(rasterizer, single, without), "the single-axis chart draws");
    chart::OptionsChartRaster single_probe(rasterizer, config_for(single, false));
    (void)single_probe.update();
    const auto single_right = static_cast<std::uint32_t>(single_probe.scene().plot.right()) + 3;
    expect(single_right > right + 20 &&
               ink_in(without, single.w, single_right, static_cast<std::uint32_t>(plot.y), single.w,
                      static_cast<std::uint32_t>(plot.bottom())) < 12,
           "and without it the plot is wider and the right margin is empty");

    // A finished reveal and a finished rescale equal the static render.
    Cell reveal{combo(false)};
    reveal.spec.options.animations = chart::ChartAnimationOptions{};
    reveal.advance_ms = 20000.0;
    std::vector<std::uint8_t> done;
    std::vector<std::uint8_t> still;
    expect(draw_cell(rasterizer, reveal, done) && draw_cell(rasterizer, mixed, still) &&
               done == still,
           "a finished reveal equals the static chart");
    Cell rescale{combo(false)};
    rescale.spec.options.animations = chart::ChartAnimationOptions{};
    rescale.advance_ms = 20000.0;
    rescale.then = combo(false);
    for (double& v : rescale.then->series[0].data) {
        v *= 3.0;
    }
    Cell target{*rescale.then};
    std::vector<std::uint8_t> rescaled;
    std::vector<std::uint8_t> target_px;
    expect(draw_cell(rasterizer, rescale, rescaled) && draw_cell(rasterizer, target, target_px) &&
               rescaled == target_px,
           "a finished rescale equals the static chart of the new data");
    Cell mid = rescale;
    mid.advance_ms = 150.0;
    std::vector<std::uint8_t> mid_px;
    expect(draw_cell(rasterizer, mid, mid_px) && mid_px != rescaled && mid_px != still,
           "a rescale in flight is another frame");

    // Two independent runs are identical.
    std::vector<std::uint8_t> again;
    expect(draw_cell(rasterizer, mixed, again) && again == with,
           "drawing twice gives the same bytes");
}

// The brush overview and the detail chart it zooms, synced through a ChartSyncGroup.
Panel brush_panel(bool dark) {
    chart::ChartSpec base;
    base.type = chart::ChartType::Area;
    base.options.xaxis.categories = months(12);
    base.series = {series("Visits", {30, 34, 29, 41, 52, 47, 60, 58, 66, 61, 74, 80})};
    base.options.legend.show = false;
    base.options.stroke.width = 2.0f;
    base.options.stroke.curve = chart::ChartCurve::Smooth;
    chart::ChartSpec overview = themed(base, dark);
    overview.options.selection.enabled = true;
    overview.options.yaxis.show = false;
    overview.options.yaxis.labels.show = false;
    overview.options.xaxis.tick_placement = chart::ChartTickPlacement::On; // edge to edge
    chart::ChartSpec detail = themed(base, dark);
    detail.type = chart::ChartType::Line;
    detail.options.zoom.enabled = true;
    detail.options.markers.size = 3.5f;
    detail.options.title.text = "Visits, selected months";

    static chart::ChartTextContext ctx{};
    ctx = {g_font.get(), 1.0f};
    static std::unique_ptr<chart::ChartInteraction> ov;
    static std::unique_ptr<chart::ChartInteraction> dt;
    ov = std::make_unique<chart::ChartInteraction>(overview);
    dt = std::make_unique<chart::ChartInteraction>(detail);
    chart::ChartSyncGroup group;
    const auto mo = group.join();
    const auto md = group.join();
    (void)ov->set_brush_window({3.0, 8.0});
    (void)chart::sync_chart(group, mo, chart::ChartSyncRole::Brush, *ov);
    (void)chart::sync_chart(group, md, chart::ChartSyncRole::View, *dt, false);

    Cell top;
    top.spec = ov->effective_spec();
    top.w = 560;
    top.h = 120;
    top.prepare = [](chart::OptionsChartRaster& r) {
        ov->set_text_context(ctx);
        ov->set_drawn(&r.spec(), &r.scene());
        (void)r.set_overlay(ov->overlay_model());
    };
    Cell bottom;
    bottom.spec = dt->effective_spec();
    bottom.w = 560;
    bottom.h = 240;
    Panel p;
    p.dark = dark;
    p.cells = {bottom, top};
    p.vertical = true;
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
        tessera::testing::out() << "chart-axes-golden: skipped (ThorVG is not compiled in)\n";
        return 0;
    }
    auto face = tessera::ui::text::FontFace::load_from_file(TESSERA_CHART_TEXT_FONT);
    if (!face.has_value()) {
        tessera::testing::err() << "chart-axes-golden: cannot load the test font\n";
        return 1;
    }
    g_font = std::make_unique<chart::FontChartTextBackend>(*face);

    analytic(*rasterizer);

    std::map<std::string, Panel> panels;
    for (const bool dark : {false, true}) {
        const std::string tone = dark ? "_dark" : "_light";
        panels["axes" + tone] = {{{log_line(dark)}, {reversed_bars(dark)}, {opposite_line(dark)}},
                                 dark};
        panels["mixed" + tone] = {{{combo(dark)}, {stacked_mixed(dark)}, {stacked_areas(dark)}},
                                  dark};
        panels["rtl" + tone] = {{{rtl_area(dark)}, {[&] {
                                     Cell c{reversed_bars(dark)};
                                     c.spec.options.xaxis.reversed = true;
                                     c.spec.options.yaxis.reversed = false;
                                     c.spec.options.yaxis.opposite = true;
                                     c.spec.options.title.text = "Reversed x, y opposite";
                                     c.spec.options.subtitle.text = {};
                                     return c;
                                 }()}},
                                dark};
        panels["monochrome" + tone] = {{{monochrome_bars(dark)}, {monochrome_mixed(dark)}}, dark};
        Cell cross_mixed{crosshair_chart(combo(dark))};
        cross_mixed.prepare = hover_at(0.42, 0.35);
        Cell cross_log{crosshair_chart(log_line(dark))};
        cross_log.prepare = hover_at(0.6, 0.5);
        panels["crosshair" + tone] = {{cross_mixed, cross_log}, dark};
        panels["brush_sync" + tone] = brush_panel(dark);
    }
    panels["colors_light"] = {{{point_colors(false)}, {distributed(false)}, {fill_options(false)}},
                              false};
    panels["colors_dark"] = {{{point_colors(true)}, {distributed(true)}, {fill_options(true)}},
                             true};
    {
        Panel reveal;
        Panel rescale;
        for (const double ms : {0.0, 260.0, 520.0, 20000.0}) {
            Cell c{combo(false)};
            c.spec.options.animations.enabled = true;
            c.spec.options.animations.speed_ms = 800.0;
            c.spec.options.animations.gradually = false;
            c.spec.options.animations.easing = {};
            c.advance_ms = ms;
            c.w = 320;
            c.h = 220;
            reveal.cells.push_back(c);
        }
        for (const double ms : {0.0, 110.0, 230.0, 20000.0}) {
            Cell c{combo(false)};
            c.spec.options.animations.enabled = true;
            c.spec.options.animations.dynamic_speed_ms = 350.0;
            c.spec.options.animations.easing = {};
            c.advance_ms = ms;
            c.then = c.spec;
            for (double& v : c.then->series[0].data) {
                v *= 3.0;
            }
            for (double& v : c.then->series[2].data) {
                v *= 3.0;
            }
            c.w = 320;
            c.h = 220;
            rescale.cells.push_back(c);
        }
        panels["anim_reveal_light"] = reveal;
        panels["anim_rescale_light"] = rescale;
    }
    for (const auto& [name, panel] : panels) {
        const std::vector<std::uint8_t> pixels = composite(*rasterizer, panel);
        if (pixels.empty()) {
            continue;
        }
        const std::vector<std::uint8_t> again = composite(*rasterizer, panel);
        expect(pixels == again, (name + " is deterministic").c_str());
        check_golden(name, pixels, panel);
    }
    if (g_failures != 0) {
        tessera::testing::err() << g_failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "chart-axes-golden: ok\n";
    return 0;
}
