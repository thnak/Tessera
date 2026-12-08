// SPDX-License-Identifier: MIT

#include "options_chart_internal.hpp"
#include "stock_chart_internal.hpp"
#include "tessera/ui/chart/chart_curve.hpp"
#include "tessera/ui/chart/chart_scale.hpp"
#include "tessera/ui/chart/chart_time_axis.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <tuple>

namespace tessera::ui::chart {
namespace {

using namespace stock_detail;
using tessera::time::Instant;

constexpr float kInset = kOptionsChartInset;
constexpr float kPaneGap = 6.0f;
constexpr float kAuxRatio = 0.16f; // the RSI and MACD panes, fraction of the plot height
constexpr float kMinPriceHeight = 24.0f;
constexpr float kMinPlotWidth = 32.0f;
constexpr float kLineWidth = 1.5f;
constexpr float kLastPriceDash[] = {5.0f, 3.0f};
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

// Unit positions of the bars and ticks on the shared x axis, in microseconds (linear time, or
// trading time).
struct XAxis {
    std::vector<double> bars;
    double lo = 0.0;
    double hi = 1.0;
    std::vector<double> tick_units;
    std::vector<Instant> tick_times;
    ChartTimeUnit unit = ChartTimeUnit::Day;
};

double median_gap(const std::vector<double>& units, double fallback) {
    std::vector<double> gaps;
    for (std::size_t i = 1; i < units.size(); ++i) {
        if (units[i] > units[i - 1]) {
            gaps.push_back(units[i] - units[i - 1]);
        }
    }
    if (gaps.empty()) {
        return fallback;
    }
    const auto mid = gaps.begin() + static_cast<std::ptrdiff_t>(gaps.size() / 2);
    std::nth_element(gaps.begin(), mid, gaps.end());
    return *mid;
}

std::optional<XAxis> make_x_axis(const StockChartSpec& spec) {
    const StockChartOptions& o = spec.options;
    const Instant first = spec.bars.front().time;
    const Instant last = spec.bars.back().time;
    XAxis ax;
    if (o.x_mode == StockXMode::Business) {
        const auto scale = StockBusinessScale::make(o.calendar, first, last);
        if (!scale) {
            return std::nullopt;
        }
        for (const StockBar& bar : spec.bars) {
            ax.bars.push_back(static_cast<double>(scale->offset_us(bar.time)));
        }
        const double g = median_gap(ax.bars, static_cast<double>(tessera::time::kMicrosPerHour));
        ax.lo = ax.bars.front() - 0.5 * g;
        ax.hi = ax.bars.back() + 0.5 * g;
        ax.unit = ChartTimeUnit::Day; // session opens
        const StockBusinessTicks ticks = scale->ticks(o.time_tick_amount);
        for (const Instant t : ticks.ticks) {
            const auto unit = static_cast<double>(scale->offset_us(t));
            if (unit >= ax.lo &&
                unit <= ax.hi) { // a session open before the first bar is off the axis
                ax.tick_times.push_back(t);
                ax.tick_units.push_back(unit);
            }
        }
        return ax;
    }
    for (const StockBar& bar : spec.bars) {
        ax.bars.push_back(static_cast<double>(first.micros_until(bar.time).value_or(0)));
    }
    const double g = median_gap(ax.bars, static_cast<double>(tessera::time::kMicrosPerDay));
    ax.lo = -0.5 * g;
    ax.hi = ax.bars.back() + 0.5 * g;
    const Instant from =
        first.plus_micros(static_cast<std::int64_t>(std::floor(ax.lo))).value_or(first);
    const Instant to =
        last.plus_micros(static_cast<std::int64_t>(std::ceil(0.5 * g))).value_or(last);
    const ChartTimeViewRepair view = chart_time_view_from_bounds(from, to);
    const ChartZonedTimeTicks ticks =
        chart_zoned_time_ticks(view.view, o.calendar.zone, o.time_tick_amount);
    ax.unit = ticks.step.unit;
    for (const Instant t : ticks.ticks) {
        ax.tick_times.push_back(t);
        ax.tick_units.push_back(static_cast<double>(first.micros_until(t).value_or(0)));
    }
    return ax;
}

StockIndicatorLines compute_indicator(const StockIndicatorSpec& input,
                                      const std::vector<double>& closes,
                                      const StockChartSpec& spec) {
    StockIndicatorLines out;
    out.spec = stock_indicator_resolved(input);
    const StockIndicatorSpec& s = out.spec;
    switch (s.kind) {
    case StockIndicatorKind::Sma:
        out.primary = stock_sma(closes, s.period);
        break;
    case StockIndicatorKind::Ema:
        out.primary = stock_ema(closes, s.period);
        break;
    case StockIndicatorKind::Bollinger: {
        StockBollinger b = stock_bollinger(closes, s.period, s.deviations);
        out.primary = std::move(b.middle);
        out.upper = std::move(b.upper);
        out.lower = std::move(b.lower);
        break;
    }
    case StockIndicatorKind::Rsi:
        out.primary = stock_rsi(closes, s.period);
        break;
    case StockIndicatorKind::Macd: {
        StockMacd m = stock_macd(closes, s.period, s.slow_period, s.signal_period);
        out.primary = std::move(m.line);
        out.signal = std::move(m.signal);
        out.histogram = std::move(m.histogram);
        break;
    }
    case StockIndicatorKind::Vwap:
        out.primary = stock_vwap(spec.bars, &spec.options.calendar.zone);
        break;
    }
    return out;
}

bool overlay(StockIndicatorKind kind) noexcept {
    return kind != StockIndicatorKind::Rsi && kind != StockIndicatorKind::Macd;
}

detail::Domain price_domain(const StockChartOptions& o, const detail::Extent& ext) {
    if (!o.log_scale) {
        return detail::make_domain(chart_nice_scale(ext.lo, ext.hi, o.yaxis.tick_amount, false),
                                   o.yaxis.min, o.yaxis.max);
    }
    // Nice ticks in log10 space: gridlines are evenly spaced on screen.
    const ChartNiceScale scale =
        chart_nice_scale(std::log10(ext.lo), std::log10(ext.hi), o.yaxis.tick_amount, false);
    detail::Domain d = detail::make_domain(
        scale, o.yaxis.min ? std::optional<double>(std::log10(*o.yaxis.min)) : std::nullopt,
        o.yaxis.max ? std::optional<double>(std::log10(*o.yaxis.max)) : std::nullopt);
    d.min = std::pow(10.0, d.min);
    d.max = std::pow(10.0, d.max);
    for (double& t : d.ticks) {
        t = std::pow(10.0, t);
    }
    return d;
}

std::vector<float> ys_of(const std::vector<double>& values, const Rect& pane, double lo,
                         double hi) {
    std::vector<float> ys;
    ys.reserve(values.size());
    for (const double v : values) {
        ys.push_back(std::isfinite(v) ? detail::pixel_of(v, lo, hi, pane.bottom(), pane.y)
                                      : std::numeric_limits<float>::quiet_NaN());
    }
    return ys;
}

std::vector<float> ys_of(const std::vector<double>& values, const StockPriceMap& map) {
    std::vector<float> ys;
    ys.reserve(values.size());
    for (const double v : values) {
        ys.push_back(std::isfinite(v) ? map.y(v) : std::numeric_limits<float>::quiet_NaN());
    }
    return ys;
}

struct Panes {
    Rect price;
    Rect volume;
    Rect rsi;
    Rect macd;
};

std::optional<Panes> make_panes(const StockChartOptions& o, bool rsi, bool macd, std::uint32_t w,
                                std::uint32_t h, const StockTextInset& inset) {
    const Rect plot{kInset + inset.left, kInset + inset.top,
                    static_cast<float>(w) - 2.0f * kInset - inset.left - inset.right,
                    static_cast<float>(h) - 2.0f * kInset - inset.top - inset.bottom};
    const float vol_h = o.show_volume ? plot.height * o.volume_height : 0.0f;
    const float rsi_h = rsi ? plot.height * kAuxRatio : 0.0f;
    const float macd_h = macd ? plot.height * kAuxRatio : 0.0f;
    const int count = (o.show_volume ? 1 : 0) + (rsi ? 1 : 0) + (macd ? 1 : 0);
    const float price_h =
        plot.height - vol_h - rsi_h - macd_h - kPaneGap * static_cast<float>(count);
    if (plot.width < kMinPlotWidth || price_h < kMinPriceHeight) {
        return std::nullopt;
    }
    Panes p;
    float y = plot.y;
    p.price = {plot.x, y, plot.width, price_h};
    y += price_h;
    for (auto [enabled, height, pane] :
         {std::tuple{o.show_volume, vol_h, &p.volume}, std::tuple{rsi, rsi_h, &p.rsi},
          std::tuple{macd, macd_h, &p.macd}}) {
        if (enabled) {
            y += kPaneGap;
            *pane = {plot.x, y, plot.width, height};
            y += height;
        }
    }
    return p;
}

float x_pixel(const XAxis& ax, double unit, const Rect& plot) {
    return plot.x + static_cast<float>((unit - ax.lo) / (ax.hi - ax.lo)) * plot.width;
}

} // namespace

StockChartScene build_stock_chart_scene(const StockChartSpec& spec, std::uint32_t width,
                                        std::uint32_t height, const StockTextInset& inset) {
    StockChartScene scene;
    if (has_chart_errors(validate_stock_chart(spec))) {
        return scene;
    }
    const StockChartOptions& o = spec.options;
    const bool has_rsi = std::ranges::any_of(spec.indicators, [](const StockIndicatorSpec& s) {
        return s.kind == StockIndicatorKind::Rsi;
    });
    const bool has_macd = std::ranges::any_of(spec.indicators, [](const StockIndicatorSpec& s) {
        return s.kind == StockIndicatorKind::Macd;
    });
    const auto panes = make_panes(o, has_rsi, has_macd, width, height, inset);
    const auto axis = make_x_axis(spec);
    if (!panes || !axis) {
        return scene;
    }
    scene.price_plot = panes->price;
    scene.volume_plot = panes->volume;
    scene.rsi_plot = panes->rsi;
    scene.macd_plot = panes->macd;
    const StockChartPalette pal = stock_chart_palette(o);
    const Rect& plot = panes->price;

    const std::vector<double> closes = stock_closes(spec.bars);
    for (const StockIndicatorSpec& s : spec.indicators) {
        scene.indicators.push_back(compute_indicator(s, closes, spec));
    }

    detail::Extent ext;
    for (const StockBar& bar : spec.bars) {
        ext.add(bar.low);
        ext.add(bar.high);
    }
    for (const StockIndicatorLines& line : scene.indicators) {
        if (overlay(line.spec.kind)) {
            for (const auto* values : {&line.primary, &line.upper, &line.lower}) {
                for (const double v : *values) {
                    ext.add(v);
                }
            }
        }
    }
    const detail::Domain domain = price_domain(o, ext);
    scene.price = {domain.min, domain.max, plot.y, plot.bottom(), o.log_scale};
    scene.price_ticks = domain.ticks;
    scene.time_ticks = axis->tick_times;
    scene.time_unit = axis->unit;

    for (const double u : axis->bars) {
        scene.centers.push_back(x_pixel(*axis, u, plot));
    }
    scene.band = stock_band_width(scene.centers, std::min(24.0f, plot.width * 0.5f));
    for (const double u : axis->tick_units) {
        scene.time_tick_x.push_back(x_pixel(*axis, u, plot));
    }

    StockCandleInput candles;
    candles.bars = spec.bars;
    candles.centers = scene.centers;
    candles.band = scene.band;
    candles.body_ratio = o.body_width;
    candles.price = scene.price;
    candles.glyph = o.glyph;
    candles.hollow_up = o.hollow_up;
    scene.candles = layout_candles(candles);
    scene.last_price = stock_last_price(spec.bars, scene.price);
    if (o.show_volume) {
        scene.volumes =
            layout_volume({spec.bars, scene.centers, scene.band, o.body_width, panes->volume, 0.0});
    }

    // Grids and axes of every pane.
    const std::vector<float> dash = chart_dash_pattern(o.grid.stroke_dash_array);
    path::PathShape grid = fill_shape(pal.grid);
    path::PathShape axes = fill_shape(pal.axis);
    const double aux_hi = 100.0;
    auto frame = [&](const Rect& pane, std::span<const float> horizontal_at) {
        if (o.grid.show) {
            for (const float y : horizontal_at) {
                add_rule(grid.path, pane, y, true, dash);
            }
            for (const float x : scene.time_tick_x) {
                add_rule(grid.path, pane, x, false, dash);
            }
        }
        if (o.yaxis.show) {
            add_rect(axes.path, {pane.x, pane.y, 1.0f, pane.height});
        }
        add_rect(axes.path, {pane.x, pane.bottom() - 1.0f, pane.width, 1.0f});
    };
    std::vector<float> price_rules;
    for (const double t : scene.price_ticks) {
        price_rules.push_back(scene.price.y(t));
    }
    frame(panes->price, price_rules);
    if (o.show_volume) {
        frame(panes->volume, {});
    }
    if (has_rsi) {
        const Rect& pane = panes->rsi;
        frame(pane, std::vector<float>{detail::pixel_of(30.0, 0.0, aux_hi, pane.bottom(), pane.y),
                                       detail::pixel_of(70.0, 0.0, aux_hi, pane.bottom(), pane.y)});
    }
    // The MACD domain: every line and histogram value, always including zero.
    detail::Domain macd_domain;
    if (has_macd) {
        detail::Extent macd_ext;
        macd_ext.add(0.0);
        for (const StockIndicatorLines& line : scene.indicators) {
            if (line.spec.kind == StockIndicatorKind::Macd) {
                for (const auto* values : {&line.primary, &line.signal, &line.histogram}) {
                    for (const double v : *values) {
                        macd_ext.add(v);
                    }
                }
            }
        }
        macd_domain = detail::make_domain(chart_nice_scale(macd_ext.lo, macd_ext.hi, 4, true),
                                          std::nullopt, std::nullopt);
        std::vector<float> rules;
        for (const double t : macd_domain.ticks) {
            rules.push_back(detail::pixel_of(t, macd_domain.min, macd_domain.max,
                                             panes->macd.bottom(), panes->macd.y));
        }
        frame(panes->macd, rules);
        add_rule(axes.path, panes->macd,
                 detail::pixel_of(0.0, macd_domain.min, macd_domain.max, panes->macd.bottom(),
                                  panes->macd.y),
                 true, {});
    }
    for (path::PathShape* shape : {&grid, &axes}) {
        if (!shape->path.segments.empty()) {
            scene.shapes.push_back(std::move(*shape));
        }
    }

    for (path::PathShape& shape : volume_shapes(scene.volumes, pal)) {
        scene.shapes.push_back(std::move(shape));
    }

    // Overlays: the Bollinger band fill goes under the glyphs, the lines over them.
    std::size_t color = 0;
    auto next_color = [&] { return pal.indicators[color++ % pal.indicators.size()]; };
    std::vector<path::PathShape> over;
    for (const StockIndicatorLines& line : scene.indicators) {
        const StockIndicatorKind kind = line.spec.kind;
        if (kind == StockIndicatorKind::Macd) {
            const path::Rgba8 macd_color = next_color();
            const path::Rgba8 signal_color = next_color();
            const Rect& pane = panes->macd;
            const float zero =
                detail::pixel_of(0.0, macd_domain.min, macd_domain.max, pane.bottom(), pane.y);
            path::PathShape up = fill_shape(with_alpha(pal.up, 150));
            path::PathShape down = fill_shape(with_alpha(pal.down, 150));
            const float half = 0.5f * scene.band * o.body_width;
            for (std::size_t i = 0; i < line.histogram.size(); ++i) {
                if (!std::isfinite(line.histogram[i])) {
                    continue;
                }
                const float y = detail::pixel_of(line.histogram[i], macd_domain.min,
                                                 macd_domain.max, pane.bottom(), pane.y);
                add_rect((line.histogram[i] >= 0.0 ? up : down).path,
                         {scene.centers[i] - half, std::min(y, zero), 2.0f * half,
                          std::max(std::fabs(zero - y), 1.0f)});
            }
            for (path::PathShape* shape : {&down, &up}) {
                if (!shape->path.segments.empty()) {
                    over.push_back(std::move(*shape));
                }
            }
            path::PathShape macd_line = stroke_shape(macd_color, kLineWidth);
            add_runs(macd_line.path, scene.centers,
                     ys_of(line.primary, pane, macd_domain.min, macd_domain.max));
            path::PathShape signal_line = stroke_shape(signal_color, kLineWidth);
            add_runs(signal_line.path, scene.centers,
                     ys_of(line.signal, pane, macd_domain.min, macd_domain.max));
            over.push_back(std::move(macd_line));
            over.push_back(std::move(signal_line));
        } else if (kind == StockIndicatorKind::Rsi) {
            path::PathShape rsi_line = stroke_shape(next_color(), kLineWidth);
            add_runs(rsi_line.path, scene.centers, ys_of(line.primary, panes->rsi, 0.0, aux_hi));
            over.push_back(std::move(rsi_line));
        } else {
            const path::Rgba8 c = next_color();
            if (kind == StockIndicatorKind::Bollinger) {
                path::PathShape band = fill_shape(with_alpha(c, 34));
                add_bands(band.path, scene.centers, ys_of(line.upper, scene.price),
                          ys_of(line.lower, scene.price));
                if (!band.path.segments.empty()) {
                    scene.shapes.push_back(std::move(band));
                }
                for (const auto* edge : {&line.upper, &line.lower}) {
                    path::PathShape edge_line = stroke_shape(with_alpha(c, 170), 1.0f);
                    add_runs(edge_line.path, scene.centers, ys_of(*edge, scene.price));
                    over.push_back(std::move(edge_line));
                }
            }
            path::PathShape main_line = stroke_shape(c, kLineWidth);
            add_runs(main_line.path, scene.centers, ys_of(line.primary, scene.price));
            over.push_back(std::move(main_line));
        }
    }
    for (path::PathShape& shape : candle_shapes(scene.candles, pal)) {
        scene.shapes.push_back(std::move(shape));
    }
    for (path::PathShape& shape : over) {
        if (!shape.path.segments.empty()) {
            scene.shapes.push_back(std::move(shape));
        }
    }
    if (o.show_last_price && scene.last_price && scene.last_price->inside) {
        path::PathShape marker = fill_shape(scene.last_price->up ? pal.up : pal.down);
        add_rule(marker.path, plot, scene.last_price->y, true, kLastPriceDash);
        scene.shapes.push_back(std::move(marker));
    }
    return scene;
}

} // namespace tessera::ui::chart
