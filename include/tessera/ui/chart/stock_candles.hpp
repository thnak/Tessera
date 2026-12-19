// SPDX-License-Identifier: MIT
//
// StockChart glyph layout (docs/design/chart-companion-types.md section 2): OHLCV bars in, candle,
// OHLC and volume glyph records out, in raster pixels (y down). Pure and deterministic: the caller
// supplies the x centre of every bar (from a linear time view or a business-time scale), so the
// glyph width comes from the time band between neighbouring bars and a gap in the data (a weekend
// on a business axis, a missing bar on a linear one) never widens a glyph.
//
// Direction: a bar is up when close >= open. The non-colour cue is the fill: with hollow_up an up
// candle is drawn as an outline and a down candle filled, so the direction survives a grayscale
// or colour-blind view. OHLC glyphs carry the direction in the colour only (the open tick points
// left and the close tick right, which is the cue).

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/time/instant.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace tessera::ui::chart {

namespace path = tessera::rendering::path;

struct StockBar {
    tessera::time::Instant time;
    double open = 0.0;
    double high = 0.0;
    double low = 0.0;
    double close = 0.0;
    double volume = 0.0;
};

// Finite open, high, low, close with low <= min(open, close) and high >= max(open, close). The
// volume is checked separately (a bad volume is drawn as none, a bad price is not drawn at all).
[[nodiscard]] bool stock_bar_valid(const StockBar& bar) noexcept;

enum class StockAppendResult : std::uint8_t {
    Appended,    // a newer bar was added
    UpdatedLast, // the same time as the last bar: the live candle is replaced in place
    Rejected,    // an invalid bar, or one older than the last
};

// Streaming: applies one tick. A bar with the time of the last bar replaces it (the live candle
// updates in place), a newer one is appended; with max_bars > 0 the oldest bars are dropped so the
// vector never exceeds it. No animation is involved: the next draw shows the new state.
StockAppendResult stock_append(std::vector<StockBar>& bars, const StockBar& bar,
                               std::size_t max_bars = 0);

enum class StockGlyph : std::uint8_t { Candlestick, Ohlc };

// Linear map from a price to a y pixel; log maps through log10 (needs min > 0, else it is linear).
// Prices outside [min, max] clamp to the edges; an empty domain maps to the middle.
struct StockPriceMap {
    double min = 0.0;
    double max = 1.0;
    float top = 0.0f;    // y of max
    float bottom = 1.0f; // y of min
    bool log = false;

    [[nodiscard]] float y(double price) const noexcept;
};

struct StockSegment {
    path::PointF a;
    path::PointF b;
};

struct StockCandle {
    std::size_t index = 0; // the bar this glyph belongs to
    StockGlyph glyph = StockGlyph::Candlestick;
    bool up = true;
    bool hollow = false; // draw the body as an outline (candlestick only)
    float x = 0.0f;      // centre
    // Candlestick: the body (at least min_body_px tall, so a doji is visible) and the two wicks,
    // from the high to the body top and from the body bottom to the low (zero length when the body
    // reaches the extreme).
    rendering::rhi::Rect body;
    StockSegment wick_upper;
    StockSegment wick_lower;
    // OHLC: the stem from high to low, the open tick to the left and the close tick to the right.
    StockSegment stem;
    StockSegment open_tick;
    StockSegment close_tick;
};

struct StockCandleInput {
    std::span<const StockBar> bars;
    std::span<const float> centers; // x of each bar, same length as bars
    float band = 0.0f;              // pixels of one bar's time slot, see stock_band_width
    float body_ratio = 0.7f;        // fraction of the band the glyph uses, 0.1 to 1
    StockPriceMap price;
    StockGlyph glyph = StockGlyph::Candlestick;
    bool hollow_up = true;
    float min_body_px = 1.0f;
};

// One record per valid bar, in bar order; an invalid bar is skipped (its index is missing).
[[nodiscard]] std::vector<StockCandle> layout_candles(const StockCandleInput& input);

// The median positive gap between consecutive centres; `fallback` for fewer than two distinct
// centres. Robust against a few wide gaps (a weekend on a linear axis).
[[nodiscard]] float stock_band_width(std::span<const float> centers, float fallback);

struct StockVolumeBar {
    std::size_t index = 0;
    bool up = true;
    rendering::rhi::Rect rect;
};

struct StockVolumeInput {
    std::span<const StockBar> bars;
    std::span<const float> centers;
    float band = 0.0f;
    float body_ratio = 0.7f;
    rendering::rhi::Rect pane;
    double max_volume = 0.0; // the value of a full-height bar; 0 or less uses stock_max_volume
};

[[nodiscard]] double stock_max_volume(std::span<const StockBar> bars) noexcept;

// Bars grow up from the pane bottom, at least one pixel tall; a bar with a zero, negative or
// non-finite volume, or an invalid price, has no record.
[[nodiscard]] std::vector<StockVolumeBar> layout_volume(const StockVolumeInput& input);

} // namespace tessera::ui::chart
