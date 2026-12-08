// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/stock_readout.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {

std::optional<StockLastPrice> stock_last_price(std::span<const StockBar> bars,
                                               const StockPriceMap& map) noexcept {
    const StockBar* last = nullptr;
    const StockBar* before = nullptr;
    for (std::size_t i = bars.size(); i-- > 0;) {
        if (!stock_bar_valid(bars[i])) {
            continue;
        }
        if (last == nullptr) {
            last = &bars[i];
        } else {
            before = &bars[i];
            break;
        }
    }
    if (last == nullptr) {
        return std::nullopt;
    }
    StockLastPrice out;
    out.price = last->close;
    out.up = last->close >= (before != nullptr ? before->close : last->open);
    out.y = map.y(last->close);
    out.inside = last->close >= map.min && last->close <= map.max;
    return out;
}

std::optional<StockReadout> stock_readout_at(std::span<const StockBar> bars,
                                             std::span<const float> centers, float x,
                                             float max_distance) noexcept {
    const std::size_t count = std::min(bars.size(), centers.size());
    std::optional<std::size_t> best;
    float best_distance = 0.0f;
    // A linear scan: obviously right, and a chart holds at most a few thousand bars.
    for (std::size_t i = 0; i < count; ++i) {
        if (!stock_bar_valid(bars[i])) {
            continue;
        }
        const float distance = std::fabs(centers[i] - x);
        if (!best.has_value() || distance < best_distance) {
            best = i;
            best_distance = distance;
        }
    }
    if (!best.has_value() || best_distance > max_distance) {
        return std::nullopt;
    }
    const StockBar& bar = bars[*best];
    StockReadout out;
    out.index = *best;
    out.time = bar.time;
    out.open = bar.open;
    out.high = bar.high;
    out.low = bar.low;
    out.close = bar.close;
    out.volume = std::isfinite(bar.volume) ? bar.volume : 0.0;
    out.change = bar.close - bar.open;
    out.change_percent = bar.open != 0.0 ? 100.0 * out.change / bar.open : 0.0;
    out.up = bar.close >= bar.open;
    out.x = centers[*best];
    return out;
}

} // namespace tessera::ui::chart
