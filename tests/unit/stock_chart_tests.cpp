// SPDX-License-Identifier: MIT
//
// StockChart: the options record and its TESSERA_CHART_STOCK_* diagnostics, the pane layout and
// scene (candles, volume, indicator lines, last-price marker, linear and business-time axes) and
// the raster's streaming append. A counting rasterizer stands in for ThorVG; pixels are in the
// golden test.

#include "stock_test_support.hpp"
#include "tessera/ui/chart/stock_chart.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>

using namespace tessera::test::stock;

namespace {

constexpr std::uint32_t kW = 400;
constexpr std::uint32_t kH = 300;

chart::StockChartSpec base_spec(int bars = 20) {
    chart::StockChartSpec spec;
    spec.bars = daily_bars(bars);
    return spec;
}

bool has_code(const std::vector<chart::ChartDiagnostic>& d, const char* code,
              chart::ChartDiagnosticSeverity severity = chart::ChartDiagnosticSeverity::Error) {
    return std::ranges::any_of(d, [&](const chart::ChartDiagnostic& x) {
        return x.code == code && x.severity == severity;
    });
}

std::size_t stroked_shapes(const chart::StockChartScene& scene) {
    return static_cast<std::size_t>(std::ranges::count_if(
        scene.shapes, [](const rp::PathShape& s) { return s.paint.stroke.has_value(); }));
}

void test_validation() {
    using S = chart::ChartDiagnosticSeverity;
    expect(chart::validate_stock_chart(base_spec()).empty(),
           "stock_validate: the sample spec is clean");
    chart::StockChartSpec none;
    expect(has_code(chart::validate_stock_chart(none), "TESSERA_CHART_STOCK_NO_BARS"),
           "stock_validate: no bars");

    auto order = base_spec();
    order.bars[3].time = order.bars[2].time;
    const auto d = chart::validate_stock_chart(order);
    expect(has_code(d, "TESSERA_CHART_STOCK_BAR_ORDER") && d.front().path == "bars[3].time",
           "stock_validate: equal times are not increasing, the path names the bar");

    auto ohlc = base_spec();
    ohlc.bars[5].high = ohlc.bars[5].low - 1.0;
    expect(has_code(chart::validate_stock_chart(ohlc), "TESSERA_CHART_STOCK_BAR_OHLC"),
           "stock_validate: high below low");
    ohlc = base_spec();
    ohlc.bars[2].close = std::nan("");
    expect(has_code(chart::validate_stock_chart(ohlc), "TESSERA_CHART_STOCK_BAR_OHLC"),
           "stock_validate: a NaN price");

    auto vol = base_spec();
    vol.bars[4].volume = -1.0;
    const auto vd = chart::validate_stock_chart(vol);
    expect(has_code(vd, "TESSERA_CHART_STOCK_VOLUME", S::Warning) && !chart::has_chart_errors(vd),
           "stock_validate: a negative volume is a warning");

    auto log = base_spec();
    log.options.log_scale = true;
    expect(chart::validate_stock_chart(log).empty(),
           "stock_validate: log scale over positive prices");
    log.bars[1].low = 0.0;
    log.bars[1].open = 0.0;
    expect(has_code(chart::validate_stock_chart(log), "TESSERA_CHART_STOCK_LOG_SCALE"),
           "stock_validate: log with a zero price");
    log = base_spec();
    log.options.log_scale = true;
    log.options.yaxis.min = -3.0;
    expect(has_code(chart::validate_stock_chart(log), "TESSERA_CHART_STOCK_LOG_SCALE"),
           "stock_validate: log with a bad bound");

    auto ind = base_spec();
    ind.indicators = {{chart::StockIndicatorKind::Sma, -3},
                      {chart::StockIndicatorKind::Macd, 30, 20, 9},
                      {chart::StockIndicatorKind::Bollinger, 20, 0, 0, 11.0}};
    int errors = 0;
    for (const auto& x : chart::validate_stock_chart(ind)) {
        errors += x.code == "TESSERA_CHART_STOCK_INDICATOR" && x.severity == S::Error;
    }
    expect(errors == 3,
           "stock_validate: bad period, MACD fast not below slow, deviations out of range");
    auto warm = base_spec(10);
    warm.indicators = {{chart::StockIndicatorKind::Sma, 50}};
    expect(has_code(chart::validate_stock_chart(warm), "TESSERA_CHART_STOCK_INDICATOR", S::Warning),
           "stock_validate: a period longer than the data warns");

    auto cal = base_spec();
    cal.options.x_mode = chart::StockXMode::Business;
    expect(has_code(chart::validate_stock_chart(cal), "TESSERA_CHART_STOCK_CALENDAR"),
           "stock_validate: a business axis needs a calendar");
    cal.options.calendar = chart::StockCalendar::weekdays(0, 1440);
    expect(chart::validate_stock_chart(cal).empty(), "stock_validate: a valid business calendar");

    auto opt = base_spec();
    opt.options.body_width = 0.05f;
    opt.options.volume_height = 0.5f;
    opt.options.yaxis.min = 10.0;
    opt.options.yaxis.max = 5.0;
    opt.options.yaxis.tick_amount = 1;
    opt.options.time_tick_amount = 40;
    const auto od = chart::validate_stock_chart(opt);
    expect(has_code(od, "TESSERA_CHART_STOCK_BODY_WIDTH") &&
               has_code(od, "TESSERA_CHART_STOCK_PANE") && has_code(od, "TESSERA_CHART_STOCK_AXIS"),
           "stock_validate: body width, pane height and axis options are range checked");
    expect(chart::stock_indicator_resolved({chart::StockIndicatorKind::Macd}).slow_period == 26 &&
               chart::stock_indicator_resolved({chart::StockIndicatorKind::Rsi}).period == 14 &&
               chart::stock_indicator_resolved({chart::StockIndicatorKind::Sma, 7}).period == 7,
           "stock_validate: zero periods take the textbook defaults");
}

void test_panes_and_scene() {
    auto spec = base_spec();
    spec.indicators = {
        {chart::StockIndicatorKind::Sma, 5},        {chart::StockIndicatorKind::Ema, 8},
        {chart::StockIndicatorKind::Bollinger, 10}, {chart::StockIndicatorKind::Vwap},
        {chart::StockIndicatorKind::Rsi, 6},        {chart::StockIndicatorKind::Macd, 3, 6, 3}};
    const auto scene = chart::build_stock_chart_scene(spec, kW, kH);
    expect(!scene.shapes.empty() && scene.candles.size() == 20 && scene.volumes.size() == 20,
           "stock_scene: one candle and one volume bar per bar");
    expect(scene.price_plot.height > scene.volume_plot.height &&
               scene.volume_plot.y >= scene.price_plot.bottom() &&
               scene.rsi_plot.y >= scene.volume_plot.bottom() &&
               scene.macd_plot.y >= scene.rsi_plot.bottom() &&
               scene.macd_plot.bottom() <= static_cast<float>(kH) - 8.0f + 0.01f,
           "stock_scene: panes stack price, volume, RSI, MACD inside the raster");
    expect(scene.indicators.size() == 6 && scene.indicators[0].primary.size() == 20,
           "stock_scene: one aligned result per indicator");
    double lo = 1e30;
    double hi = -1e30;
    for (const auto& b : spec.bars) {
        lo = std::min(lo, b.low);
        hi = std::max(hi, b.high);
    }
    expect(scene.price.min <= lo && scene.price.max >= hi,
           "stock_scene: the price domain holds every bar");
    expect(!scene.price_ticks.empty() && std::ranges::all_of(scene.price_ticks,
                                                             [&](double t) {
                                                                 return t >= scene.price.min &&
                                                                        t <= scene.price.max;
                                                             }),
           "stock_scene: price ticks lie inside the domain");
    bool ascending = true;
    for (std::size_t i = 1; i < scene.centers.size(); ++i) {
        ascending = ascending && scene.centers[i] > scene.centers[i - 1];
    }
    expect(ascending && scene.centers.front() > scene.price_plot.x &&
               scene.centers.back() < scene.price_plot.right(),
           "stock_scene: bar centres ascend inside the plot");
    expect(scene.band > 0.0f && scene.band <= scene.price_plot.width / 19.0f + 1.0f,
           "stock_scene: the band is one bar slot");
    expect(!scene.time_ticks.empty() && scene.time_ticks.size() == scene.time_tick_x.size(),
           "stock_scene: time ticks have pixels");
    expect(stroked_shapes(scene) >= 7, "stock_scene: overlay, RSI and MACD lines are strokes");
}

void test_cues_and_marker() {
    auto spec = base_spec();
    auto scene = chart::build_stock_chart_scene(spec, kW, kH);
    expect(stroked_shapes(scene) == 1 && scene.candles[0].glyph == chart::StockGlyph::Candlestick,
           "stock_scene: up candles are outlines by default (the hollow cue)");
    spec.options.hollow_up = false;
    expect(stroked_shapes(chart::build_stock_chart_scene(spec, kW, kH)) == 0,
           "stock_scene: hollow_up false draws every body filled");

    spec = base_spec();
    expect(scene.last_price && scene.last_price->inside,
           "stock_scene: the last price is inside the pane");
    const auto& last = scene.shapes.back();
    const bool at_y = !last.path.segments.empty() && last.paint.fill.has_value() &&
                      near(last.path.segments[0].p0.y, std::floor(scene.last_price->y));
    expect(at_y, "stock_scene: the last shape is the dashed marker at the last close");
    spec.options.show_last_price = false;
    expect(chart::build_stock_chart_scene(spec, kW, kH).shapes.size() == scene.shapes.size() - 1,
           "stock_scene: show_last_price false drops the marker shape");
    spec.options.show_volume = false;
    const auto no_volume = chart::build_stock_chart_scene(spec, kW, kH);
    expect(no_volume.volumes.empty() && no_volume.volume_plot.width == 0.0f &&
               no_volume.price_plot.height > scene.price_plot.height,
           "stock_scene: no volume pane gives the height to the price pane");
    spec.options.glyph = chart::StockGlyph::Ohlc;
    const auto ohlc = chart::build_stock_chart_scene(spec, kW, kH);
    expect(ohlc.candles.size() == 20 && ohlc.candles[0].glyph == chart::StockGlyph::Ohlc &&
               stroked_shapes(ohlc) == 0,
           "stock_scene: OHLC glyphs are filled strokes of rectangles");
}

void test_empty_scenes() {
    expect(chart::build_stock_chart_scene(chart::StockChartSpec{}, kW, kH).shapes.empty(),
           "stock_scene: a spec with errors has no shapes");
    expect(chart::build_stock_chart_scene(base_spec(), 40, 30).shapes.empty(),
           "stock_scene: a raster too small for the panes has no shapes");
}

void test_log_axis() {
    chart::StockChartSpec spec;
    double price = 50.0;
    for (int i = 0; i < 6; ++i, price *= 2.0) {
        spec.bars.push_back(
            bar(utc(2026, 12, 7 + i), price, price * 1.05, price * 0.95, price * 1.02, 100));
    }
    spec.options.log_scale = true;
    const auto scene = chart::build_stock_chart_scene(spec, kW, kH);
    expect(scene.price_ticks.size() >= 3 && scene.price.log, "stock_scene: log axis with ticks");
    bool even = true;
    for (std::size_t i = 2; i < scene.price_ticks.size(); ++i) {
        const float a =
            scene.price.y(scene.price_ticks[i - 2]) - scene.price.y(scene.price_ticks[i - 1]);
        const float b =
            scene.price.y(scene.price_ticks[i - 1]) - scene.price.y(scene.price_ticks[i]);
        even = even && near(a, b, 0.01);
    }
    expect(even, "stock_scene: log gridlines are evenly spaced on screen");
    // Doubling prices step equal distances up the axis.
    expect(near(scene.price.y(100.0) - scene.price.y(200.0),
                scene.price.y(200.0) - scene.price.y(400.0), 0.01),
           "stock_scene: equal ratios are equal heights");
}

void test_business_axis() {
    chart::StockChartSpec spec;
    spec.options.calendar = chart::StockCalendar::weekdays(540, 900);
    for (const auto t :
         {utc(2026, 12, 4, 13), utc(2026, 12, 4, 14), utc(2026, 12, 7, 9), utc(2026, 12, 7, 10)}) {
        spec.bars.push_back(bar(t, 10, 12, 9, 11, 50));
    }
    spec.options.x_mode = chart::StockXMode::Business;
    const auto biz = chart::build_stock_chart_scene(spec, kW, kH);
    expect(biz.centers.size() == 4, "stock_scene: business axis draws every bar");
    const float g1 = biz.centers[1] - biz.centers[0];
    const float g2 = biz.centers[2] - biz.centers[1];
    const float g3 = biz.centers[3] - biz.centers[2];
    expect(near(g1, g2, 0.01) && near(g2, g3, 0.01),
           "stock_scene: the weekend takes no width on a business axis");
    expect(!biz.time_ticks.empty() && biz.time_ticks.front() == utc(2026, 12, 7, 9) &&
               biz.time_tick_x.front() > biz.price_plot.x,
           "stock_scene: business ticks are session opens inside the axis");
    spec.options.x_mode = chart::StockXMode::Time;
    const auto lin = chart::build_stock_chart_scene(spec, kW, kH);
    expect((lin.centers[2] - lin.centers[1]) > 10.0f * (lin.centers[1] - lin.centers[0]),
           "stock_scene: the same bars on a linear axis keep the weekend gap");
}

void test_raster_and_streaming() {
    CountingRasterizer rasterizer;
    chart::StockChartConfig cfg;
    cfg.width = kW;
    cfg.height = kH;
    cfg.spec = base_spec(12);
    cfg.spec.indicators = {{chart::StockIndicatorKind::Sma, 4}};
    chart::StockChartRaster raster(rasterizer, cfg);
    expect(raster.pixels().size() == static_cast<std::size_t>(kW) * kH * 4U,
           "stock_raster: RGBA8 image");
    expect(!raster.readout_at(100.0f).has_value(),
           "stock_raster: no readout before the first update");
    auto u = raster.update();
    expect(u.changed && u.full && !u.failed && rasterizer.calls == 1 &&
               rasterizer.last_shapes == raster.scene().shapes.size(),
           "stock_raster: the first update draws the scene");
    expect(!raster.update().changed && rasterizer.calls == 1,
           "stock_raster: an unchanged chart draws nothing");

    // The live candle updates in place.
    chart::StockBar live = raster.spec().bars.back();
    live.close += 2.0;
    live.high = std::max(live.high, live.close);
    expect(raster.append(live) == chart::StockAppendResult::UpdatedLast &&
               raster.spec().bars.size() == 12,
           "stock_stream: the same time replaces the last bar");
    expect(raster.update().changed && rasterizer.calls == 2, "stock_stream: one redraw per update");
    // No tween: the state right after the append is the final state of a fresh chart.
    chart::StockChartConfig fresh_cfg = cfg;
    fresh_cfg.spec = raster.spec();
    chart::StockChartRaster fresh(rasterizer, fresh_cfg);
    (void)fresh.update();
    bool same = fresh.scene().candles.size() == raster.scene().candles.size();
    for (std::size_t i = 0; same && i < fresh.scene().candles.size(); ++i) {
        same = fresh.scene().candles[i].body.y == raster.scene().candles[i].body.y &&
               fresh.scene().candles[i].body.height == raster.scene().candles[i].body.height &&
               fresh.scene().candles[i].x == raster.scene().candles[i].x;
    }
    expect(same && fresh.scene().shapes.size() == raster.scene().shapes.size(),
           "stock_stream: no per-tick animation, the live candle is drawn in its final state");

    chart::StockBar next = bar(utc(2026, 12, 7 + 12), live.close, live.close + 1.0,
                               live.close - 1.0, live.close + 0.5, 10);
    expect(raster.append(next) == chart::StockAppendResult::Appended &&
               raster.spec().bars.size() == 13,
           "stock_stream: a newer time appends");
    expect(raster.update().changed && raster.scene().candles.size() == 13,
           "stock_stream: the new candle is drawn");
    const int calls = rasterizer.calls;
    expect(raster.append(bar(utc(2026, 12, 7), 1, 2, 0, 1)) == chart::StockAppendResult::Rejected &&
               !raster.update().changed && rasterizer.calls == calls,
           "stock_stream: a rejected tick draws nothing");

    const auto r = raster.readout_at(raster.scene().centers.back() + 1.0f);
    expect(r && r->index == 12 && near(r->close, next.close),
           "stock_raster: the crosshair readout snaps to the last bar");
    expect(!raster.readout_at(raster.scene().price_plot.right() + 200.0f).has_value(),
           "stock_raster: no readout away from the bars");
}

void test_max_bars_and_set_spec() {
    CountingRasterizer rasterizer;
    chart::StockChartConfig cfg;
    cfg.width = kW;
    cfg.height = kH;
    cfg.spec = base_spec(5);
    cfg.spec.options.max_bars = 6;
    chart::StockChartRaster raster(rasterizer, cfg);
    (void)raster.update();
    for (int i = 0; i < 4; ++i) {
        (void)raster.append(bar(utc(2026, 12, 20 + i), 100, 101, 99, 100.5, 1));
    }
    expect(raster.spec().bars.size() == 6 && raster.spec().bars.back().time == utc(2026, 12, 23),
           "stock_stream: max_bars bounds the retained bars");

    std::vector<chart::ChartDiagnostic> diagnostics;
    chart::StockChartSpec broken = base_spec();
    broken.bars.clear();
    expect(!raster.set_spec(broken, &diagnostics) &&
               has_code(diagnostics, "TESSERA_CHART_STOCK_NO_BARS") &&
               raster.spec().bars.size() == 6,
           "stock_raster: set_spec refuses an invalid spec and keeps the old one");
    const int before = rasterizer.calls;
    expect(raster.set_spec(base_spec(8)) && raster.update().changed &&
               rasterizer.calls == before + 1,
           "stock_raster: set_spec redraws");
    bool threw = false;
    try {
        chart::StockChartConfig bad = cfg;
        bad.spec.bars.clear();
        chart::StockChartRaster refused(rasterizer, bad);
    } catch (const std::invalid_argument& e) {
        threw = std::string(e.what()).find("TESSERA_CHART_STOCK_NO_BARS") != std::string::npos;
    }
    expect(threw, "stock_raster: the constructor names the first error");
    threw = false;
    try {
        chart::StockChartConfig big = cfg;
        big.width = 9000;
        chart::StockChartRaster refused(rasterizer, big);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    expect(threw, "stock_raster: an oversized raster is refused");
}

} // namespace

int main() {
    test_validation();
    test_panes_and_scene();
    test_cues_and_marker();
    test_empty_scenes();
    test_log_axis();
    test_business_axis();
    test_raster_and_streaming();
    test_max_bars_and_set_spec();
    return g_failures == 0 ? 0 : 1;
}
