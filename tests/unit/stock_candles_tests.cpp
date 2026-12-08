// SPDX-License-Identifier: MIT
//
// Candle, OHLC and volume glyph layout, the last-price marker, the crosshair readout and the
// streaming append rule (docs/design/chart-companion-types.md section 2).

#include "stock_test_support.hpp"
#include "tessera/ui/chart/stock_candles.hpp"
#include "tessera/ui/chart/stock_readout.hpp"

using namespace tessera::test::stock;

namespace {

// y = 100 - price: price 0 at the bottom (y 100), price 100 at the top (y 0).
chart::StockPriceMap unit_map() {
    return {0.0, 100.0, 0.0f, 100.0f, false};
}

std::vector<chart::StockBar> sample() {
    return {bar(utc(2026, 12, 7), 40, 70, 30, 60, 100), // up
            bar(utc(2026, 12, 8), 60, 65, 10, 20, 50),  // down
            bar(utc(2026, 12, 9), 50, 55, 45, 50, 0)};  // doji
}

chart::StockCandleInput input_for(const std::vector<chart::StockBar>& bars,
                                  const std::vector<float>& centers) {
    chart::StockCandleInput in;
    in.bars = bars;
    in.centers = centers;
    in.band = 20.0f;
    in.body_ratio = 0.5f;
    in.price = unit_map();
    return in;
}

void test_candlestick_layout() {
    const auto bars = sample();
    const std::vector<float> centers = {10, 30, 50};
    const auto c = chart::layout_candles(input_for(bars, centers));
    expect(c.size() == 3, "stock_candle_layout: one record per bar");
    // Up bar: open 40 -> y 60, close 60 -> y 40; body 40..60, 10 wide centred on x 10.
    expect(c[0].up && c[0].hollow, "stock_candle_layout: an up candle is hollow by default");
    expect(near(c[0].body.x, 5.0) && near(c[0].body.width, 10.0),
           "stock_candle_layout: body width is band * ratio");
    expect(near(c[0].body.y, 40.0) && near(c[0].body.height, 20.0),
           "stock_candle_layout: body spans open to close");
    expect(near(c[0].wick_upper.a.y, 30.0) && near(c[0].wick_upper.b.y, 40.0),
           "stock_candle_layout: upper wick runs from the high to the body top");
    expect(near(c[0].wick_lower.a.y, 60.0) && near(c[0].wick_lower.b.y, 70.0),
           "stock_candle_layout: lower wick runs from the body bottom to the low");
    expect(near(c[0].wick_upper.a.x, 10.0) && near(c[0].wick_lower.b.x, 10.0),
           "stock_candle_layout: wicks sit on the centre");
    // Down bar: open 60 -> y 40, close 20 -> y 80.
    expect(!c[1].up && !c[1].hollow, "stock_candle_layout: a down candle is filled");
    expect(near(c[1].body.y, 40.0) && near(c[1].body.height, 40.0),
           "stock_candle_layout: down body");
    expect(near(c[1].wick_upper.a.y, 35.0) && near(c[1].wick_lower.b.y, 90.0),
           "stock_candle_layout: down wicks");
    // Doji: a one pixel body centred on the price, wicks stop at its edges.
    expect(c[2].up && near(c[2].body.height, 1.0) && near(c[2].body.y, 49.5),
           "stock_candle_layout: a doji keeps a minimum body");
    expect(near(c[2].wick_upper.a.y, 45.0) && near(c[2].wick_upper.b.y, 49.5) &&
               near(c[2].wick_lower.a.y, 50.5) && near(c[2].wick_lower.b.y, 55.0),
           "stock_candle_layout: doji wicks meet the minimum body");
}

void test_hollow_cue_and_ohlc() {
    const auto bars = sample();
    const std::vector<float> centers = {10, 30, 50};
    auto in = input_for(bars, centers);
    in.hollow_up = false;
    expect(!chart::layout_candles(in)[0].hollow,
           "stock_candle_layout: hollow_up false fills up candles");
    in.glyph = chart::StockGlyph::Ohlc;
    in.hollow_up = true;
    const auto o = chart::layout_candles(in);
    expect(!o[0].hollow, "stock_ohlc_layout: an OHLC glyph is never hollow");
    expect(near(o[0].stem.a.y, 30.0) && near(o[0].stem.b.y, 70.0) && near(o[0].stem.a.x, 10.0),
           "stock_ohlc_layout: the stem spans high to low");
    expect(near(o[0].open_tick.a.x, 5.0) && near(o[0].open_tick.b.x, 10.0) &&
               near(o[0].open_tick.a.y, 60.0),
           "stock_ohlc_layout: the open tick points left at the open");
    expect(near(o[0].close_tick.a.x, 10.0) && near(o[0].close_tick.b.x, 15.0) &&
               near(o[0].close_tick.a.y, 40.0),
           "stock_ohlc_layout: the close tick points right at the close");
}

void test_invalid_and_clamp() {
    auto bars = sample();
    bars[1].high = 5.0; // below the low: invalid
    const std::vector<float> centers = {10, 30, 50};
    const auto c = chart::layout_candles(input_for(bars, centers));
    expect(c.size() == 2 && c[0].index == 0 && c[1].index == 2,
           "stock_candle_layout: an invalid bar is skipped and indices are kept");
    auto in = input_for(bars, centers);
    in.price.max = 50.0; // the first bar's high (70) is above the domain
    const auto clamped = chart::layout_candles(in);
    expect(near(clamped[0].wick_upper.a.y, 0.0),
           "stock_candle_layout: prices clamp to the pane edge");
}

void test_log_map_and_band() {
    const chart::StockPriceMap log{1.0, 100.0, 0.0f, 200.0f, true};
    expect(near(log.y(1.0), 200.0) && near(log.y(100.0), 0.0) && near(log.y(10.0), 100.0, 1e-4),
           "stock_price_map: a log axis puts 10 halfway between 1 and 100");
    const chart::StockPriceMap bad{-1.0, 100.0, 0.0f, 100.0f, true};
    expect(near(bad.y(49.5), 50.0, 1e-3),
           "stock_price_map: log with min <= 0 falls back to linear");
    const chart::StockPriceMap flat{5.0, 5.0, 0.0f, 100.0f, false};
    expect(near(flat.y(5.0), 50.0), "stock_price_map: an empty domain maps to the middle");

    const std::vector<float> uneven = {0, 10, 20, 30, 100};
    expect(near(chart::stock_band_width(uneven, 7.0f), 10.0),
           "stock_band_width: the median gap ignores one wide gap");
    const std::vector<float> one = {5};
    expect(near(chart::stock_band_width(one, 7.0f), 7.0),
           "stock_band_width: one centre gives the fallback");
}

void test_volume_layout() {
    const auto bars = sample();
    const std::vector<float> centers = {10, 30, 50};
    chart::StockVolumeInput in;
    in.bars = bars;
    in.centers = centers;
    in.band = 20.0f;
    in.body_ratio = 0.5f;
    in.pane = {0.0f, 0.0f, 100.0f, 50.0f};
    const auto v = chart::layout_volume(in);
    expect(v.size() == 2, "stock_volume_layout: a zero volume has no bar");
    expect(near(v[0].rect.height, 50.0) && near(v[0].rect.y, 0.0) && v[0].up,
           "stock_volume_layout: the largest volume fills the pane");
    expect(near(v[1].rect.height, 25.0) && near(v[1].rect.y, 25.0) && !v[1].up,
           "stock_volume_layout: heights are proportional and grow from the bottom");
    expect(near(v[0].rect.x, 5.0) && near(v[0].rect.width, 10.0),
           "stock_volume_layout: width matches the candle body");
    in.max_volume = 200.0;
    expect(near(chart::layout_volume(in)[0].rect.height, 25.0),
           "stock_volume_layout: an explicit maximum rescales");
    expect(near(chart::stock_max_volume(bars), 100.0), "stock_volume_layout: stock_max_volume");
}

void test_last_price() {
    std::vector<chart::StockBar> bars = {bar(utc(2026, 12, 7), 50, 60, 40, 50),
                                         bar(utc(2026, 12, 8), 50, 60, 40, 55)};
    auto last = chart::stock_last_price(bars, unit_map());
    expect(last && near(last->price, 55.0) && last->up && near(last->y, 45.0) && last->inside,
           "stock_last_price: a close above the previous close is up");
    bars[1].close = 45;
    last = chart::stock_last_price(bars, unit_map());
    expect(last && !last->up, "stock_last_price: a close below the previous close is down");
    bars.erase(bars.begin());
    bars[0].open = 40;
    bars[0].close = 45;
    last = chart::stock_last_price(bars, unit_map());
    expect(last && last->up, "stock_last_price: a lone bar compares with its own open");
    bars[0].high = 200;
    bars[0].close = 150;
    last = chart::stock_last_price(bars, unit_map());
    expect(last && !last->inside && near(last->y, 0.0),
           "stock_last_price: an outside price is clamped and flagged");
    expect(!chart::stock_last_price({}, unit_map()).has_value(),
           "stock_last_price: no bars, no marker");
}

void test_readout() {
    const auto bars = sample();
    const std::vector<float> centers = {10, 30, 50};
    const auto r = chart::stock_readout_at(bars, centers, 28.0f);
    expect(r && r->index == 1 && near(r->x, 30.0) && !r->up,
           "stock_readout: the nearest centre wins");
    expect(r && near(r->open, 60) && near(r->high, 65) && near(r->low, 10) && near(r->close, 20) &&
               near(r->volume, 50),
           "stock_readout: carries open, high, low, close and volume");
    expect(r && near(r->change, -40.0) && near(r->change_percent, -100.0 * 40.0 / 60.0),
           "stock_readout: change and percent against the open");
    expect(chart::stock_readout_at(bars, centers, 20.0f)->index == 0,
           "stock_readout: a tie picks the earlier bar");
    expect(!chart::stock_readout_at(bars, centers, 100.0f, 5.0f).has_value(),
           "stock_readout: nothing within max_distance gives no readout");
    expect(chart::stock_readout_at(bars, centers, 100.0f)->index == 2,
           "stock_readout: no limit snaps to the last bar");
    auto bad = bars;
    bad[1].low = 99.0;
    expect(chart::stock_readout_at(bad, centers, 28.0f)->index != 1,
           "stock_readout: an invalid bar is never read");
    bad[0].low = 99.0;
    bad[2].low = 99.0;
    expect(!chart::stock_readout_at(bad, centers, 28.0f).has_value(),
           "stock_readout: no valid bar");
}

void test_append() {
    std::vector<chart::StockBar> bars = {bar(utc(2026, 12, 7), 1, 2, 0, 1)};
    using R = chart::StockAppendResult;
    expect(chart::stock_append(bars, bar(utc(2026, 12, 8), 1, 3, 1, 2)) == R::Appended &&
               bars.size() == 2,
           "stock_append: a newer bar is appended");
    expect(chart::stock_append(bars, bar(utc(2026, 12, 8), 1, 5, 1, 4)) == R::UpdatedLast &&
               bars.size() == 2 && near(bars.back().close, 4.0) && near(bars.back().high, 5.0),
           "stock_append: the same time replaces the live candle in place");
    expect(chart::stock_append(bars, bar(utc(2026, 12, 7), 1, 2, 0, 1)) == R::Rejected &&
               bars.size() == 2,
           "stock_append: an older bar is rejected");
    expect(chart::stock_append(bars, bar(utc(2026, 12, 9), 5, 4, 3, 4)) == R::Rejected &&
               bars.size() == 2,
           "stock_append: an invalid bar is rejected");
    for (int day = 9; day < 14; ++day) {
        (void)chart::stock_append(bars, bar(utc(2026, 12, day), 1, 2, 0, 1), 3);
    }
    expect(bars.size() == 3 && bars.front().time == utc(2026, 12, 11) &&
               bars.back().time == utc(2026, 12, 13),
           "stock_append: max_bars drops the oldest bars");
}

} // namespace

int main() {
    test_candlestick_layout();
    test_hollow_cue_and_ohlc();
    test_invalid_and_clamp();
    test_log_map_and_band();
    test_volume_layout();
    test_last_price();
    test_readout();
    test_append();
    return g_failures == 0 ? 0 : 1;
}
