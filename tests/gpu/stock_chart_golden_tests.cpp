// SPDX-License-Identifier: MIT
//
// StockChart pixels (docs/design/chart-companion-types.md section 2) through the ThorVG CPU
// rasterizer: candlestick and OHLC glyphs with the hollow cue, volume, overlay and pane
// indicators, the last-price marker, log and business-time axes, light and dark.
//
//  - analytic: a down candle's body centre is exactly the down colour and an up candle's body
//  centre
//    is empty (hollow); a streamed chart equals a chart built from the final data;
//  - determinism: two independent runs produce identical bytes;
//  - golden: the panels below against tests/golden/baseline/stock_chart/*.png, bit-exact.
//    Regenerate with `--update-goldens` on the reference host.
//
// With ThorVG compiled out the test prints "stock-chart-golden: skipped" and CTest skips it.

#include "tessera/testing/err_stream.hpp"
#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/time/civil.hpp"
#include "tessera/ui/chart/stock_chart.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include <stb_image.h>
#include <stb_image_write.h>

#ifndef TESSERA_STOCK_GOLDEN_DIR
#error "TESSERA_STOCK_GOLDEN_DIR must point at tests/golden/baseline/stock_chart"
#endif

namespace {

namespace chart = tessera::ui::chart;
namespace path = tessera::rendering::path;
using tessera::time::Instant;

constexpr std::uint32_t kChartW = 300;
constexpr std::uint32_t kChartH = 260;
constexpr std::uint32_t kMargin = 8;
constexpr std::array<std::uint8_t, 4> kLight{255, 255, 255, 255};
constexpr std::array<std::uint8_t, 4> kDark{18, 22, 30, 255};

bool update_goldens = false;

bool expect(bool ok, const char* what) {
    if (!ok) {
        tessera::testing::err() << "stock-chart-golden: FAIL " << what << "\n";
    }
    return ok;
}

Instant utc(int year, int month, int day, int hour = 0, int minute = 0) {
    const std::int64_t seconds =
        tessera::time::days_from_civil(year, month, day) * 86400 + hour * 3600 + minute * 60;
    return Instant::from_micros(seconds * tessera::time::kMicrosPerSecond);
}

// A deterministic random walk from an integer generator: exact on every host.
std::vector<chart::StockBar> walk(int count, Instant start, std::int64_t step_us,
                                  std::uint32_t seed, double first = 100.0) {
    std::vector<chart::StockBar> bars;
    std::uint32_t state = seed;
    double price = first;
    for (int i = 0; i < count; ++i) {
        state = state * 1664525U + 1013904223U;
        const double delta = (static_cast<int>((state >> 16) & 0x3F) - 29) / 8.0;
        const double open = price;
        const double close = price + delta;
        const double high = std::max(open, close) + ((state >> 8) & 7U) / 4.0;
        const double low = std::min(open, close) - ((state >> 11) & 7U) / 4.0;
        const double volume = 500.0 + static_cast<double>((state >> 4) & 0x3FFU);
        bars.push_back({*start.plus_micros(step_us * i), open, high, low, close, volume});
        price = close;
    }
    return bars;
}

constexpr std::int64_t kDay = tessera::time::kMicrosPerDay;
constexpr std::int64_t kHour = tessera::time::kMicrosPerHour;

chart::StockChartSpec candles(bool dark = false) {
    chart::StockChartSpec s;
    s.bars = walk(48, utc(2026, 9, 1), kDay, 7);
    s.indicators = {{chart::StockIndicatorKind::Sma, 10},
                    {chart::StockIndicatorKind::Ema, 21},
                    {chart::StockIndicatorKind::Bollinger, 20}};
    s.options.theme.mode = dark ? chart::ChartThemeMode::Dark : chart::ChartThemeMode::Light;
    return s;
}

chart::StockChartSpec ohlc() {
    chart::StockChartSpec s;
    s.bars = walk(36, utc(2026, 9, 1, 9), kHour, 99);
    s.indicators = {{chart::StockIndicatorKind::Vwap}};
    s.options.glyph = chart::StockGlyph::Ohlc;
    return s;
}

chart::StockChartSpec panes() {
    chart::StockChartSpec s;
    s.bars = walk(60, utc(2026, 9, 1), kDay, 3);
    s.indicators = {{chart::StockIndicatorKind::Ema, 12},
                    {chart::StockIndicatorKind::Rsi},
                    {chart::StockIndicatorKind::Macd}};
    return s;
}

// Hourly bars of a 09:00-15:00 UTC session across a weekend: Friday and Monday sit side by side.
chart::StockChartSpec business() {
    chart::StockChartSpec s;
    s.options.x_mode = chart::StockXMode::Business;
    s.options.calendar = chart::StockCalendar::weekdays(540, 900);
    std::vector<chart::StockBar> all = walk(12, utc(2026, 9, 4, 9), kHour, 21);
    std::vector<chart::StockBar> monday = walk(12, utc(2026, 9, 7, 9), kHour, 22, all.back().close);
    all.insert(all.end(), monday.begin(), monday.end());
    s.bars.clear();
    for (const chart::StockBar& b : all) {
        const auto hour = (b.time.micros() / kHour) % 24;
        if (hour < 15) { // inside the session
            s.bars.push_back(b);
        }
    }
    s.indicators = {{chart::StockIndicatorKind::Sma, 6}};
    return s;
}

chart::StockChartSpec log_dark() {
    chart::StockChartSpec s;
    double price = 20.0;
    for (int i = 0; i < 30; ++i) {
        const double open = price;
        price *= i % 4 == 3 ? 0.93 : 1.07;
        s.bars.push_back({utc(2026, 9, 1 + i), open, std::max(open, price) * 1.02,
                          std::min(open, price) * 0.98, price, 800.0 + 40.0 * (i % 7)});
    }
    s.indicators = {{chart::StockIndicatorKind::Ema, 5}};
    s.options.log_scale = true;
    s.options.hollow_up = false; // colour only: the cue is optional
    s.options.up_color = path::Rgba8{250, 204, 21, 255};
    s.options.down_color = path::Rgba8{96, 165, 250, 255};
    s.options.theme.mode = chart::ChartThemeMode::Dark;
    return s;
}

struct Panel {
    std::vector<chart::StockChartSpec> specs;
    bool dark = false;
    [[nodiscard]] std::uint32_t width() const {
        return static_cast<std::uint32_t>(specs.size()) * (kChartW + kMargin) + kMargin;
    }
    [[nodiscard]] std::uint32_t height() const {
        return kChartH + 2 * kMargin;
    }
    [[nodiscard]] const std::array<std::uint8_t, 4>& background() const {
        return dark ? kDark : kLight;
    }
};

chart::StockChartConfig config_for(const chart::StockChartSpec& spec) {
    chart::StockChartConfig c;
    c.width = kChartW;
    c.height = kChartH;
    c.spec = spec;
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

std::vector<std::uint8_t> composite(path::PathRasterizer& rasterizer, const Panel& panel) {
    std::vector<std::uint8_t> image(static_cast<std::size_t>(panel.width()) * panel.height() * 4U);
    for (std::size_t i = 0; i < image.size(); i += 4) {
        std::copy(panel.background().begin(), panel.background().end(),
                  image.begin() + static_cast<std::ptrdiff_t>(i));
    }
    for (std::size_t n = 0; n < panel.specs.size(); ++n) {
        chart::StockChartRaster raster(rasterizer, config_for(panel.specs[n]));
        const auto update = raster.update();
        if (!expect(update.changed && !update.failed && !raster.scene().shapes.empty(),
                    "the stock chart draws")) {
            return {};
        }
        const std::uint32_t x0 = kMargin + static_cast<std::uint32_t>(n) * (kChartW + kMargin);
        for (std::uint32_t y = 0; y < kChartH; ++y) {
            for (std::uint32_t x = 0; x < kChartW; ++x) {
                blend(image, panel.width(), x0 + x, kMargin + y,
                      raster.pixels().data() + (static_cast<std::size_t>(y) * kChartW + x) * 4U);
            }
        }
    }
    return image;
}

const std::uint8_t* pixel(const chart::StockChartRaster& r, float x, float y) {
    return r.pixels().data() +
           (static_cast<std::size_t>(y) * kChartW + static_cast<std::size_t>(x)) * 4U;
}

bool is_color(const std::uint8_t* p, const path::Rgba8& c) {
    return p[0] == c.r && p[1] == c.g && p[2] == c.b && p[3] == c.a;
}

bool analytic(path::PathRasterizer& rasterizer) {
    bool ok = true;
    chart::StockChartSpec plain = candles();
    plain.indicators.clear(); // no overlay line crosses a body
    plain.bars.resize(24);    // wide candles: a body holds whole pixels
    chart::StockChartRaster raster(rasterizer, config_for(plain));
    (void)raster.update();
    const chart::StockChartPalette pal = chart::stock_chart_palette(raster.spec().options);
    const chart::StockCandle* down = nullptr;
    const chart::StockCandle* up = nullptr;
    for (const chart::StockCandle& c : raster.scene().candles) {
        if (c.body.height >= 8.0f && c.body.width >= 6.0f) {
            if (!c.up && down == nullptr) {
                down = &c;
            }
            if (c.up && up == nullptr) {
                up = &c;
            }
        }
    }
    if (down != nullptr && up != nullptr) {
        const std::uint8_t* d = pixel(raster, down->body.x + 0.5f * down->body.width,
                                      down->body.y + 0.5f * down->body.height);
        const std::uint8_t* u =
            pixel(raster, up->body.x + 0.5f * up->body.width, up->body.y + 0.5f * up->body.height);
        ok = expect(is_color(d, pal.down),
                    "a down candle's body centre is exactly the down colour") &&
             ok;
        ok = expect(!is_color(u, pal.up),
                    "an up candle's body centre is not the up colour (hollow)") &&
             ok;
    } else {
        ok = expect(false, "the sample has a down and an up candle with a body") && ok;
    }
    // Streaming: a chart fed the last bar by append equals one built from the final data.
    chart::StockChartSpec head = plain;
    const chart::StockBar last = head.bars.back();
    head.bars.pop_back();
    chart::StockChartRaster streamed(rasterizer, config_for(head));
    (void)streamed.update();
    ok = expect(streamed.append(last) == chart::StockAppendResult::Appended,
                "the tick is appended") &&
         ok;
    (void)streamed.update();
    ok = expect(std::ranges::equal(streamed.pixels(), raster.pixels()),
                "a streamed chart equals a chart built from the final data") &&
         ok;
    return ok;
}

bool check_golden(const std::string& name, const std::vector<std::uint8_t>& pixels,
                  const Panel& panel) {
    const std::filesystem::path baseline =
        std::filesystem::path(TESSERA_STOCK_GOLDEN_DIR) / (name + ".png");
    if (update_goldens) {
        std::error_code error;
        std::filesystem::create_directories(baseline.parent_path(), error);
        const int wrote = stbi_write_png(baseline.string().c_str(), static_cast<int>(panel.width()),
                                         static_cast<int>(panel.height()), 4, pixels.data(),
                                         static_cast<int>(panel.width()) * 4);
        tessera::testing::out() << "stock-chart-golden: wrote " << baseline.string() << "\n";
        return expect(wrote != 0, "baseline written");
    }
    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc* decoded =
        stbi_load(baseline.string().c_str(), &width, &height, &channels, STBI_rgb_alpha);
    if (decoded == nullptr) {
        return expect(false, ("cannot read baseline " + baseline.string()).c_str());
    }
    const std::vector<std::uint8_t> expected(
        decoded, decoded + static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    stbi_image_free(decoded);
    const auto diff = tessera::rendering::golden::compare_rgba(
        {panel.width(), panel.height()}, pixels,
        {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)}, expected, 0);
    return expect(diff.mismatched == 0 && !diff.size_mismatch,
                  (name + " matches the baseline bit-exactly").c_str());
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--update-goldens") {
            update_goldens = true;
        }
    }
    if (!path::path_backend_available(path::PathBackend::thorvg)) {
        tessera::testing::out() << "stock-chart-golden: skipped (ThorVG is not compiled in)\n";
        return 0;
    }
    auto rasterizer = path::make_path_rasterizer(path::PathBackend::thorvg);
    auto second = path::make_path_rasterizer(path::PathBackend::thorvg);
    if (!expect(rasterizer != nullptr && second != nullptr, "ThorVG rasterizers exist")) {
        return 1;
    }
    bool ok = analytic(*rasterizer);
    std::vector<std::pair<std::string, Panel>> panels;
    panels.push_back({"stock_candles_light", {{candles(), ohlc()}, false}});
    panels.push_back({"stock_panes_light", {{panes(), business()}, false}});
    panels.push_back({"stock_log_dark", {{log_dark(), candles(true)}, true}});
    for (const auto& [name, panel] : panels) {
        const auto image = composite(*rasterizer, panel);
        ok = expect(!image.empty() && image == composite(*second, panel),
                    "two independent runs produce identical bytes") &&
             ok;
        ok = check_golden(name, image, panel) && ok;
    }
    return ok ? 0 : 1;
}
