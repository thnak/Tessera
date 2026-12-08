// SPDX-License-Identifier: MIT
//
// StockChart text (stock_chart_text.hpp): the label margins, price, volume, pane and time labels,
// the indicator legend, the readout lines and the raster that draws them. A block font makes every
// width exact; the counting rasterizer draws nothing, so any ink in the image is text.

#include "chart_text_support.hpp"
#include "stock_test_support.hpp"
#include "tessera/ui/chart/chart_companion_text.hpp"
#include "tessera/ui/chart/stock_chart_text.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace {

namespace st = tessera::test::stock;
namespace ct = tessera::test::chart_text;
namespace chart = tessera::ui::chart;

constexpr std::uint32_t kW = 400;
constexpr std::uint32_t kH = 300;

bool check(bool ok, const char* what) {
    st::expect(ok, what);
    return ok;
}

chart::StockChartSpec spec_with(std::vector<chart::StockIndicatorSpec> indicators) {
    chart::StockChartSpec spec;
    spec.bars = st::daily_bars(30);
    spec.indicators = std::move(indicators);
    return spec;
}

std::size_t ink(std::span<const std::uint8_t> pixels) {
    std::size_t n = 0;
    for (std::size_t i = 3; i < pixels.size(); i += 4) {
        n += pixels[i] != 0 ? 1U : 0U;
    }
    return n;
}

void margins_and_labels() {
    ct::BlockBackend backend;
    const chart::ChartTextContext ctx{&backend, 1.0f};
    const chart::StockChartSpec spec = spec_with({{chart::StockIndicatorKind::Sma, 10}});
    const chart::StockChartScene probe = chart::build_stock_chart_scene(spec, kW, kH);
    const chart::StockTextInset inset = chart::stock_chart_text_inset(spec, probe, ctx);
    check(inset.left >= 20.0f && inset.bottom == std::ceil(11.0f + 4.0f) && inset.top == 0.0f,
          "the margin fits the widest price label and one line of time labels");
    const chart::StockTextInset none = chart::stock_chart_text_inset(spec, probe, {});
    check(none.left == 0.0f && none.bottom == 0.0f, "no backend, no margin");

    const chart::StockChartScene scene = chart::build_stock_chart_scene(spec, kW, kH, inset);
    check(st::near(scene.price_plot.x - probe.price_plot.x, inset.left) &&
              st::near(probe.volume_plot.bottom() - scene.volume_plot.bottom(), inset.bottom),
          "the inset narrows the plot");
    check(scene.price_ticks == probe.price_ticks, "the ticks do not depend on the margin");

    const chart::ChartTextPalette pal = chart::stock_chart_text_palette(spec);
    const auto runs = chart::stock_chart_text_runs(spec, scene, ctx, pal, kW);
    check(!runs.empty(), "a stock chart has text");
    const int decimals = chart::chart_tick_decimals(scene.price_ticks);
    int price_labels = 0;
    for (const double tick : scene.price_ticks) {
        const std::string text = chart::format_chart_label(tick, {}, decimals);
        for (const auto& run : runs) {
            if (run.text == text && run.anchor == chart::ChartTextAnchor::End &&
                st::near(run.x, scene.price_plot.x - 4.0) &&
                st::near(run.y, scene.price.y(tick) + 0.5 * (8.8 - 2.2))) {
                ++price_labels;
                break;
            }
        }
    }
    check(price_labels >= 2, "price labels sit left of the pane at their ticks");
    bool legend = false;
    for (const auto& run : runs) {
        legend = legend || (run.text == "SMA 10" && run.color.r == pal.series[0].r &&
                            run.color.g == pal.series[0].g);
    }
    check(legend, "the SMA is named in its line colour");
    bool volume = false;
    for (const auto& run : runs) {
        volume = volume || (st::near(run.x, scene.volume_plot.x - 4.0) &&
                            st::near(run.y, scene.volume_plot.y + 8.8));
    }
    check(volume, "the volume pane has its maximum label");
}

void time_labels() {
    ct::BlockBackend backend;
    const chart::ChartTextContext ctx{&backend, 1.0f};
    const chart::StockChartSpec spec = spec_with({});
    const chart::StockChartScene probe = chart::build_stock_chart_scene(spec, kW, kH);
    const auto inset = chart::stock_chart_text_inset(spec, probe, ctx);
    const chart::StockChartScene scene = chart::build_stock_chart_scene(spec, kW, kH, inset);
    const auto runs =
        chart::stock_chart_text_runs(spec, scene, ctx, chart::stock_chart_text_palette(spec), kW);
    const float baseline = scene.volume_plot.bottom() + 4.0f + 8.8f;
    std::vector<const chart::ChartTextRun*> labels;
    for (const auto& run : runs) {
        if (st::near(run.y, baseline)) {
            labels.push_back(&run);
        }
    }
    check(labels.size() >= 2, "time labels under the lowest pane");
    bool inside = true;
    bool apart = true;
    for (std::size_t i = 0; i < labels.size(); ++i) {
        const float w = backend.width(labels[i]->text, labels[i]->px);
        inside = inside && labels[i]->x - 0.5f * w >= 1.9f && labels[i]->x + 0.5f * w <= kW - 1.9f;
        if (i > 0) {
            const float prev = backend.width(labels[i - 1]->text, labels[i - 1]->px);
            apart = apart && labels[i]->x - 0.5f * w > labels[i - 1]->x + 0.5f * prev;
        }
    }
    check(inside && apart, "time labels stay inside the image and do not touch");
    check(chart::stock_chart_text_runs(spec, scene, {}, chart::companion_text_palette(false), kW)
              .empty(),
          "no backend, no runs");
    check(chart::stock_chart_text_runs(spec, {}, ctx, chart::companion_text_palette(false), kW)
              .empty(),
          "an empty scene has no runs");
}

void panes_and_names() {
    ct::BlockBackend backend;
    const chart::ChartTextContext ctx{&backend, 1.0f};
    const chart::StockChartSpec spec = spec_with({{chart::StockIndicatorKind::Bollinger},
                                                  {chart::StockIndicatorKind::Rsi},
                                                  {chart::StockIndicatorKind::Macd}});
    const chart::StockChartScene probe = chart::build_stock_chart_scene(spec, kW, kH);
    const auto inset = chart::stock_chart_text_inset(spec, probe, ctx);
    const chart::StockChartScene scene = chart::build_stock_chart_scene(spec, kW, kH, inset);
    const auto runs =
        chart::stock_chart_text_runs(spec, scene, ctx, chart::stock_chart_text_palette(spec), kW);
    check(ct::find_run(runs, "Bollinger 20 2") != nullptr, "the Bollinger legend entry");
    const auto* rsi = ct::find_run(runs, "RSI 14");
    const auto* macd = ct::find_run(runs, "MACD 12 26 9");
    check(rsi != nullptr && rsi->y > scene.rsi_plot.y && rsi->y < scene.rsi_plot.bottom(),
          "the RSI pane is named inside the pane");
    check(macd != nullptr && macd->y > scene.macd_plot.y && macd->y < scene.macd_plot.bottom(),
          "the MACD pane is named inside the pane");
    check(ct::find_run(runs, "70") != nullptr && ct::find_run(runs, "30") != nullptr,
          "the RSI levels are labelled");
    check(chart::stock_indicator_name({chart::StockIndicatorKind::Sma}) == "SMA 20" &&
              chart::stock_indicator_name({chart::StockIndicatorKind::Vwap}) == "VWAP",
          "indicator names take the defaults");
}

void readout() {
    chart::StockChartSpec spec;
    chart::StockReadout r;
    r.time = tessera::time::Instant::from_micros(tessera::time::days_from_civil(2026, 9, 1) *
                                                 tessera::time::kMicrosPerDay);
    r.open = 100.0;
    r.high = 105.5;
    r.low = 99.25;
    r.close = 104.0;
    r.volume = 1500.0;
    r.change = 4.0;
    r.change_percent = 4.0;
    const auto lines = chart::stock_readout_lines(r, spec);
    check(lines.size() == 4 && lines[0] == "2026-09-01 00:00" && lines[1] == "O 100  H 105.5" &&
              lines[2] == "L 99.25  C 104" && lines[3] == "Vol 1.5K  +4 (+4%)",
          "the readout lines");
    r.change = -2.5;
    r.change_percent = -2.5;
    check(chart::stock_readout_lines(r, spec)[3] == "Vol 1.5K  -2.5 (-2.5%)", "a loss has no plus");
}

void raster() {
    ct::BlockBackend backend;
    st::CountingRasterizer rasterizer;
    chart::StockChartConfig cfg;
    cfg.width = kW;
    cfg.height = kH;
    cfg.spec = spec_with({{chart::StockIndicatorKind::Ema, 8}});
    chart::StockChartRaster plain(rasterizer, cfg);
    check(plain.update().changed && ink(plain.pixels()) == 0, "no backend draws no text");
    cfg.text = {&backend, 1.0f};
    chart::StockChartRaster text(rasterizer, cfg);
    const auto u = text.update();
    check(u.changed && !u.failed && ink(text.pixels()) > 200, "the raster composites the labels");
    check(text.scene().price_plot.x > plain.scene().price_plot.x &&
              text.scene().price_plot.bottom() < plain.scene().price_plot.bottom(),
          "the text raster keeps room for the labels");
    chart::StockChartRaster again(rasterizer, cfg);
    (void)again.update();
    check(std::ranges::equal(text.pixels(), again.pixels()), "the same spec gives the same bytes");
    check(!text.update().changed, "an unchanged chart does not redraw");
    const auto readout = text.readout_at(text.scene().centers[5]);
    check(readout.has_value() && readout->index == 5, "the readout follows the shifted plot");
    cfg.text = {&backend, 2.0f};
    chart::StockChartRaster scaled(rasterizer, cfg);
    (void)scaled.update();
    check(scaled.scene().price_plot.x > text.scene().price_plot.x, "a larger scale reserves more");
}

} // namespace

int main() {
    margins_and_labels();
    time_labels();
    panes_and_names();
    readout();
    raster();
    return st::g_failures + ct::g_failures == 0 ? 0 : 1;
}
