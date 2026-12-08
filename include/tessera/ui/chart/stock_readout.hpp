// SPDX-License-Identifier: MIT
//
// StockChart data records for the overlay layer (docs/design/chart-companion-types.md section 2):
// the last-price marker and the crosshair OHLC readout. Data only: the chart draws the marker line
// itself, while the readout is what a tooltip or a text layer shows (the path seam has no text).

#pragma once

#include "tessera/time/instant.hpp"
#include "tessera/ui/chart/stock_candles.hpp"

#include <cstddef>
#include <limits>
#include <optional>
#include <span>

namespace tessera::ui::chart {

struct StockLastPrice {
    double price = 0.0; // the last valid bar's close
    // The last close against the previous valid bar's close (against its own open when it is the
    // only bar): the colour and arrow of the marker.
    bool up = true;
    float y = 0.0f;      // the marker line, raster pixels (clamped into the pane)
    bool inside = false; // the price is within the pane's price domain
};

// nullopt when no bar is valid.
[[nodiscard]] std::optional<StockLastPrice> stock_last_price(std::span<const StockBar> bars,
                                                             const StockPriceMap& map) noexcept;

struct StockReadout {
    std::size_t index = 0;
    tessera::time::Instant time;
    double open = 0.0;
    double high = 0.0;
    double low = 0.0;
    double close = 0.0;
    double volume = 0.0;
    double change = 0.0;         // close - open
    double change_percent = 0.0; // 100 * change / open, 0 when open is 0
    bool up = true;
    float x = 0.0f; // the bar's centre: where the crosshair snaps to
};

// The valid bar whose centre is nearest to `x` (the lower index on a tie); nullopt when no bar is
// within `max_distance` pixels or there is no valid bar. `centers` are the x of each bar, as
// stock_candles.hpp takes them.
[[nodiscard]] std::optional<StockReadout>
stock_readout_at(std::span<const StockBar> bars, std::span<const float> centers, float x,
                 float max_distance = std::numeric_limits<float>::infinity()) noexcept;

} // namespace tessera::ui::chart
