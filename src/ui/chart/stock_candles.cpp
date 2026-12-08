// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/stock_candles.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {
namespace {

bool finite_volume(double v) noexcept {
    return std::isfinite(v) && v > 0.0;
}

} // namespace

bool stock_bar_valid(const StockBar& bar) noexcept {
    if (!std::isfinite(bar.open) || !std::isfinite(bar.high) || !std::isfinite(bar.low) ||
        !std::isfinite(bar.close)) {
        return false;
    }
    return bar.low <= std::min(bar.open, bar.close) && bar.high >= std::max(bar.open, bar.close);
}

StockAppendResult stock_append(std::vector<StockBar>& bars, const StockBar& bar,
                               std::size_t max_bars) {
    if (!stock_bar_valid(bar)) {
        return StockAppendResult::Rejected;
    }
    if (!bars.empty()) {
        if (bar.time < bars.back().time) {
            return StockAppendResult::Rejected;
        }
        if (bar.time == bars.back().time) {
            bars.back() = bar;
            return StockAppendResult::UpdatedLast;
        }
    }
    bars.push_back(bar);
    if (max_bars > 0 && bars.size() > max_bars) {
        bars.erase(bars.begin(),
                   bars.begin() + static_cast<std::ptrdiff_t>(bars.size() - max_bars));
    }
    return StockAppendResult::Appended;
}

float StockPriceMap::y(double price) const noexcept {
    if (!(max > min)) {
        return 0.5f * (top + bottom);
    }
    double t = 0.0;
    if (log && min > 0.0) {
        const double lo = std::log10(min);
        t = (std::log10(std::clamp(price, min, max)) - lo) / (std::log10(max) - lo);
    } else {
        t = (std::clamp(price, min, max) - min) / (max - min);
    }
    return bottom + (top - bottom) * static_cast<float>(t);
}

float stock_band_width(std::span<const float> centers, float fallback) {
    std::vector<float> gaps;
    for (std::size_t i = 1; i < centers.size(); ++i) {
        const float gap = centers[i] - centers[i - 1];
        if (gap > 0.0f) {
            gaps.push_back(gap);
        }
    }
    if (gaps.empty()) {
        return fallback;
    }
    const auto mid = gaps.begin() + static_cast<std::ptrdiff_t>(gaps.size() / 2);
    std::nth_element(gaps.begin(), mid, gaps.end());
    return *mid;
}

std::vector<StockCandle> layout_candles(const StockCandleInput& in) {
    std::vector<StockCandle> out;
    const std::size_t count = std::min(in.bars.size(), in.centers.size());
    out.reserve(count);
    const float width = in.band * std::clamp(in.body_ratio, 0.1f, 1.0f);
    for (std::size_t i = 0; i < count; ++i) {
        const StockBar& bar = in.bars[i];
        if (!stock_bar_valid(bar)) {
            continue;
        }
        StockCandle c;
        c.index = i;
        c.glyph = in.glyph;
        c.up = bar.close >= bar.open;
        c.x = in.centers[i];
        const float y_open = in.price.y(bar.open);
        const float y_close = in.price.y(bar.close);
        const float y_high = in.price.y(bar.high);
        const float y_low = in.price.y(bar.low);
        if (in.glyph == StockGlyph::Candlestick) {
            c.hollow = in.hollow_up && c.up;
            const float top = std::min(y_open, y_close);
            const float bottom = std::max(y_open, y_close);
            const float height = std::max(bottom - top, in.min_body_px);
            const float mid = 0.5f * (top + bottom);
            c.body = {c.x - 0.5f * width, mid - 0.5f * height, width, height};
            c.wick_upper = {{c.x, std::min(y_high, c.body.y)}, {c.x, c.body.y}};
            c.wick_lower = {{c.x, c.body.bottom()}, {c.x, std::max(y_low, c.body.bottom())}};
        } else {
            c.stem = {{c.x, y_high}, {c.x, y_low}};
            c.open_tick = {{c.x - 0.5f * width, y_open}, {c.x, y_open}};
            c.close_tick = {{c.x, y_close}, {c.x + 0.5f * width, y_close}};
        }
        out.push_back(c);
    }
    return out;
}

double stock_max_volume(std::span<const StockBar> bars) noexcept {
    double best = 0.0;
    for (const StockBar& bar : bars) {
        if (finite_volume(bar.volume)) {
            best = std::max(best, bar.volume);
        }
    }
    return best;
}

std::vector<StockVolumeBar> layout_volume(const StockVolumeInput& in) {
    std::vector<StockVolumeBar> out;
    const double full = in.max_volume > 0.0 ? in.max_volume : stock_max_volume(in.bars);
    if (!(full > 0.0)) {
        return out;
    }
    const std::size_t count = std::min(in.bars.size(), in.centers.size());
    const float width = in.band * std::clamp(in.body_ratio, 0.1f, 1.0f);
    for (std::size_t i = 0; i < count; ++i) {
        const StockBar& bar = in.bars[i];
        if (!stock_bar_valid(bar) || !finite_volume(bar.volume)) {
            continue;
        }
        const double ratio = std::min(bar.volume / full, 1.0);
        const float height = std::max(1.0f, static_cast<float>(ratio) * in.pane.height);
        StockVolumeBar v;
        v.index = i;
        v.up = bar.close >= bar.open;
        v.rect = {in.centers[i] - 0.5f * width, in.pane.bottom() - height, width, height};
        out.push_back(v);
    }
    return out;
}

} // namespace tessera::ui::chart
