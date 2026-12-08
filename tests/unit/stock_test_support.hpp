// SPDX-License-Identifier: MIT
//
// Shared fixtures of the StockChart tests: the expect helper, instant and bar builders and a
// counting PathRasterizer fake (no pixels).

#pragma once

#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/time/civil.hpp"
#include "tessera/ui/chart/stock_candles.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <expected>
#include <span>
#include <string_view>
#include <vector>

namespace tessera::test::stock {

namespace chart = tessera::ui::chart;
namespace rp = tessera::rendering::path;

inline int g_failures = 0;

inline void expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}

inline bool near(double a, double b, double tol = 1e-3) {
    return std::fabs(a - b) <= tol;
}

// A UTC instant from a civil date and time.
inline tessera::time::Instant utc(int year, int month, int day, int hour = 0, int minute = 0) {
    const std::int64_t seconds =
        tessera::time::days_from_civil(year, month, day) * 86400 + hour * 3600 + minute * 60;
    return tessera::time::Instant::from_micros(seconds * tessera::time::kMicrosPerSecond);
}

inline chart::StockBar bar(tessera::time::Instant time, double open, double high, double low,
                           double close, double volume = 0.0) {
    return {time, open, high, low, close, volume};
}

// `count` daily bars from 2026-12-07 UTC on a deterministic zig-zag, volume rising with the index.
inline std::vector<chart::StockBar> daily_bars(int count) {
    std::vector<chart::StockBar> bars;
    double close = 100.0;
    for (int i = 0; i < count; ++i) {
        const double open = close;
        close = open + ((i % 3 == 0) ? 3.0 : -2.0) + (i % 5) * 0.5;
        bars.push_back(bar(utc(2026, 12, 7 + i), open, std::max(open, close) + 1.5,
                           std::min(open, close) - 1.5, close, 1000.0 + 100.0 * i));
    }
    return bars;
}

class CountingRasterizer final : public rp::PathRasterizer {
public:
    [[nodiscard]] std::string_view backend_name() const noexcept override {
        return "counting-fake";
    }
    [[nodiscard]] std::expected<rp::RasterStats, rp::RasterError>
    rasterize(std::span<const rp::PathShape> shapes, const rp::RasterTarget& target) override {
        if (!target.valid()) {
            return std::unexpected(rp::RasterError::invalid_target);
        }
        ++calls;
        last_shapes = shapes.size();
        return rp::RasterStats{static_cast<std::uint32_t>(shapes.size())};
    }
    int calls = 0;
    std::size_t last_shapes = 0;
};

} // namespace tessera::test::stock
