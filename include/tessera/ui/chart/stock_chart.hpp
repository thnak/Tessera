// SPDX-License-Identifier: MIT
//
// StockChart (docs/design/chart-companion-types.md section 2): a candlestick or OHLC chart with a
// volume pane and technical indicators, drawn from a StockChartSpec into a retained RGBA8 image
// through the path seam, like OptionsChartRaster. It is its own raster rather than a ChartType of
// the options chart because its data (OHLCV bars on a time axis) and its panes differ; the record
// follows the same conventions: plain data, a validation pass with stable TESSERA_CHART_STOCK_*
// codes that never throws, a pure scene builder and a raster whose image is a function of the spec.
//
// Layout, top to bottom: the price pane (candles or OHLC glyphs, overlay indicators SMA, EMA,
// Bollinger bands and VWAP, the last-price marker line), the volume pane, an RSI pane when an RSI
// indicator is present and a MACD pane when a MACD indicator is present. All panes share the x
// axis.
//
// X axis: Time places bars on a linear time view (chart_time_view.hpp, ticks in the calendar's
// zone); Business places them on the compressed axis of a trading calendar (stock_calendar.hpp).
//
// Text: when StockChartConfig::text has a backend the raster reserves room for the price labels
// and the time labels (a StockTextInset), then draws them over the image (stock_chart_text.hpp:
// price, volume, RSI and MACD pane labels, time ticks, an indicator legend). The crosshair readout
// is data (stock_readout.hpp, StockChartRaster::readout_at, stock_readout_lines).
//
// Streaming: append() applies one tick. A bar with the time of the last bar replaces it, a newer
// one is added; the next update() redraws the image. Nothing animates per tick (the live candle is
// simply drawn in its new state), so a feed of ticks costs one redraw per update() and no wake.

#pragma once

#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/ui/chart/chart_options.hpp"
#include "tessera/ui/chart/chart_raster.hpp"
#include "tessera/ui/chart/chart_text_layout.hpp"
#include "tessera/ui/chart/chart_time_axis.hpp"
#include "tessera/ui/chart/stock_calendar.hpp"
#include "tessera/ui/chart/stock_candles.hpp"
#include "tessera/ui/chart/stock_indicators.hpp"
#include "tessera/ui/chart/stock_readout.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace tessera::ui::chart {

enum class StockIndicatorKind : std::uint8_t { Sma, Ema, Bollinger, Rsi, Macd, Vwap };

// An indicator is a derived series, not a chart type. A parameter of 0 takes the default of the
// kind: SMA, EMA and Bollinger 20, RSI 14, MACD 12 / 26 / 9 (period = fast, slow_period,
// signal_period).
struct StockIndicatorSpec {
    StockIndicatorKind kind = StockIndicatorKind::Sma;
    int period = 0;
    int slow_period = 0;
    int signal_period = 0;
    double deviations = 2.0; // Bollinger band width in standard deviations
};

enum class StockXMode : std::uint8_t { Time, Business };

struct StockChartOptions {
    StockGlyph glyph = StockGlyph::Candlestick;
    StockXMode x_mode = StockXMode::Time;
    // The zone of the Time axis ticks, and the sessions of the Business axis.
    StockCalendar calendar;
    bool log_scale = false;
    bool hollow_up = true;   // up candles are outlines, down candles filled (the non-colour cue)
    float body_width = 0.7f; // fraction of the bar's time slot a glyph uses, 0.1 to 1
    bool show_volume = true;
    float volume_height = 0.2f; // fraction of the plot height, 0.05 to 0.3
    bool show_last_price = true;
    // Streaming: the oldest bars are dropped past this count; 0 keeps all.
    std::size_t max_bars = 0;
    ChartYAxisOptions yaxis; // price axis bounds (forced min and max) and tick_amount
    int time_tick_amount = 6;
    ChartGridOptions grid;
    ChartThemeOptions theme;
    std::optional<path::Rgba8> up_color;
    std::optional<path::Rgba8> down_color;
};

struct StockChartSpec {
    std::vector<StockBar> bars;
    std::vector<StockIndicatorSpec> indicators;
    StockChartOptions options;
};

// Diagnostics, in a deterministic order (bars, indicators, then options). A spec with no Error is
// drawable. Codes:
//   TESSERA_CHART_STOCK_NO_BARS      no bar
//   TESSERA_CHART_STOCK_BAR_ORDER    bar times are not strictly increasing (path bars[i].time)
//   TESSERA_CHART_STOCK_BAR_OHLC     a non-finite price or low/high not enclosing open and close
//   TESSERA_CHART_STOCK_VOLUME       a negative or non-finite volume, drawn as none (warning)
//   TESSERA_CHART_STOCK_LOG_SCALE    log scale with a price or forced bound at or below 0
//   TESSERA_CHART_STOCK_INDICATOR    a period or deviation outside its range (periods 1..500, MACD
//                                    fast below slow, deviations 0..10), or a period longer than
//                                    the data so it never leaves warm-up (warning)
//   TESSERA_CHART_STOCK_CALENDAR     Business axis with an invalid calendar, a data range of more
//                                    than kStockMaxScaleDays days, or no trading time in the range
//   TESSERA_CHART_STOCK_BODY_WIDTH   body_width outside 0.1..1
//   TESSERA_CHART_STOCK_PANE         volume_height outside 0.05..0.3
//   TESSERA_CHART_STOCK_AXIS         a forced price bound that is not finite or not min below max,
//                                    tick_amount or time_tick_amount outside 2..20
[[nodiscard]] std::vector<ChartDiagnostic> validate_stock_chart(const StockChartSpec& spec);

// The defaults of an indicator with its zero parameters filled in.
[[nodiscard]] StockIndicatorSpec stock_indicator_resolved(StockIndicatorSpec spec) noexcept;

struct StockChartPalette {
    path::Rgba8 up;
    path::Rgba8 down;
    path::Rgba8 grid;
    path::Rgba8 axis;
    std::vector<path::Rgba8> indicators; // the colours indicator lines take in order, wrapping
};
[[nodiscard]] StockChartPalette stock_chart_palette(const StockChartOptions& options);

// One computed indicator, aligned to the bars (NaN in the warm-up).
struct StockIndicatorLines {
    StockIndicatorSpec spec;       // resolved
    std::vector<double> primary;   // SMA, EMA, RSI, VWAP, Bollinger middle, MACD line
    std::vector<double> upper;     // Bollinger upper
    std::vector<double> lower;     // Bollinger lower
    std::vector<double> signal;    // MACD signal
    std::vector<double> histogram; // MACD histogram
};

struct StockChartScene {
    std::vector<path::PathShape> shapes; // draw order: grids, axes, volume, bands, glyphs, lines
    rendering::rhi::Rect price_plot;     // raster pixels; a pane that is absent has width 0
    rendering::rhi::Rect volume_plot;
    rendering::rhi::Rect rsi_plot;
    rendering::rhi::Rect macd_plot;
    std::vector<float> centers; // x of each bar, raster pixels
    float band = 0.0f;
    StockPriceMap price;
    std::vector<double> price_ticks;
    std::vector<tessera::time::Instant> time_ticks;
    std::vector<float> time_tick_x;
    std::vector<StockCandle> candles;
    std::vector<StockVolumeBar> volumes;
    std::vector<StockIndicatorLines> indicators;
    std::optional<StockLastPrice> last_price;
    ChartTimeUnit time_unit = ChartTimeUnit::Day; // the step of time_ticks, for their labels
};

// Extra margin, in raster pixels, between the raster edge and the panes: the room the labels take.
struct StockTextInset {
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;
};

// An empty scene (no shapes) for a spec with an Error, or a raster too small for the panes.
[[nodiscard]] StockChartScene build_stock_chart_scene(const StockChartSpec& spec,
                                                      std::uint32_t width, std::uint32_t height,
                                                      const StockTextInset& inset = {});

struct StockChartConfig {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    StockChartSpec spec;
    path::Rgba8 background{0, 0, 0, 0};
    // The text engine and device scale; a null backend draws no text and reserves no margin.
    ChartTextContext text;
};

class StockChartRaster final {
public:
    // Throws std::invalid_argument for a zero or oversized raster (kMaxChartRaster*) or a spec with
    // an Error diagnostic; what() names the first diagnostic code and path.
    StockChartRaster(path::PathRasterizer& rasterizer, const StockChartConfig& config);

    // Replaces the spec (same size). False, with the old spec kept, for a spec with an Error.
    [[nodiscard]] bool set_spec(const StockChartSpec& spec,
                                std::vector<ChartDiagnostic>* diagnostics = nullptr);

    // One streaming tick, see stock_append. Rejected leaves the chart unchanged; otherwise the
    // next update() redraws.
    StockAppendResult append(const StockBar& bar);

    [[nodiscard]] ChartRasterUpdate update();
    void invalidate() noexcept {
        invalid_ = true;
    }

    // The crosshair data under `x` (raster pixels) after an update(); nullopt before the first
    // update(), over empty space (further than half a bar from any centre) or for no bars.
    [[nodiscard]] std::optional<StockReadout> readout_at(float x) const noexcept;

    [[nodiscard]] const StockChartSpec& spec() const noexcept {
        return config_.spec;
    }
    [[nodiscard]] const StockChartScene& scene() const noexcept {
        return scene_;
    }
    [[nodiscard]] std::span<const std::uint8_t> pixels() const noexcept {
        return pixels_;
    }
    [[nodiscard]] std::uint32_t width() const noexcept {
        return config_.width;
    }
    [[nodiscard]] std::uint32_t height() const noexcept {
        return config_.height;
    }

private:
    path::PathRasterizer* rasterizer_;
    StockChartConfig config_;
    StockChartScene scene_;
    std::vector<std::uint8_t> pixels_;
    bool rendered_ = false;
    bool invalid_ = true;
    bool scene_ready_ = false;
};

} // namespace tessera::ui::chart
