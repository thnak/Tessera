// SPDX-License-Identifier: MIT
//
// Shared fixtures of the chart_line tests: a deterministic signal and PathRasterizer fakes. The
// "column" rasterizer paints, for every stroked segment, the pixels the segment crosses in each
// pixel column. Its output at a column depends only on the geometry in that column, which is the
// locality property the real rasterizer has (up to antialiasing reach) and the raster cache relies
// on, so cache logic is testable without ThorVG.

#pragma once

#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/chart/chart_series.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <vector>

namespace tessera::test::chart_line {

namespace path = tessera::rendering::path;
namespace chart = tessera::ui::chart;

inline bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "chart_line: " << message << "\n";
    }
    return condition;
}

// A smooth wave with a fast ripple and a periodic spike, integer-driven so it is bit-exact.
[[nodiscard]] inline float signal(std::uint64_t index) {
    const double slow = std::sin(static_cast<double>(index % 4000) * 0.0031415926);
    const double fast = 0.25 * std::sin(static_cast<double>(index % 97) * 0.4);
    const double spike = index % 311 == 0 ? 0.6 : 0.0;
    return static_cast<float>(0.5 + 0.3 * slow + fast * 0.3 + spike * 0.3);
}

// Appends `count` samples spaced `dt` apart, continuing from `next_index`.
inline void feed(chart::ChartSeriesRing& ring, std::uint64_t& next_index, std::size_t count,
                 double dt) {
    for (std::size_t i = 0; i < count; ++i, ++next_index) {
        const double at = ring.empty() ? dt : ring.newest().timestamp + dt;
        const bool ok = ring.append({at, signal(next_index)});
        (void)ok;
    }
}

class ColumnRasterizer final : public path::PathRasterizer {
public:
    [[nodiscard]] std::string_view backend_name() const noexcept override {
        return "column-fake";
    }

    [[nodiscard]] std::expected<path::RasterStats, path::RasterError>
    rasterize(std::span<const path::PathShape> shapes, const path::RasterTarget& target) override {
        ++calls;
        if (!target.valid()) {
            return std::unexpected(path::RasterError::invalid_target);
        }
        for (const path::PathShape& shape : shapes) {
            if (shape.paint.fill.has_value()) {
                fill_polygon(shape, target);
            }
            if (!shape.paint.stroke.has_value()) {
                continue;
            }
            path::PointF previous{};
            bool have_previous = false;
            for (const path::PathSegment& segment : shape.path.segments) {
                if (segment.kind == path::SegmentKind::move_to) {
                    previous = segment.p0;
                    have_previous = true;
                    if (shape.path.segments.size() == 1) {
                        plot(target, previous, previous, shape.paint.stroke->color);
                    }
                } else if (segment.kind == path::SegmentKind::line_to && have_previous) {
                    plot(target, previous, segment.p0, shape.paint.stroke->color);
                    previous = segment.p0;
                }
            }
        }
        return path::RasterStats{static_cast<std::uint32_t>(shapes.size())};
    }

    std::uint32_t calls = 0;

private:
    // An area fill (issue #1110): the shape is the polyline closed through two baseline points, so
    // everything but its last two points is the top edge; each top segment fills down to the
    // bottom of the target. Local to a column like the stroke, so bands stay byte-identical.
    static void fill_polygon(const path::PathShape& shape, const path::RasterTarget& target) {
        std::vector<path::PointF> top;
        for (const path::PathSegment& segment : shape.path.segments) {
            if (segment.kind == path::SegmentKind::move_to ||
                segment.kind == path::SegmentKind::line_to) {
                top.push_back(segment.p0);
            }
        }
        for (std::size_t i = 1; i + 2 < top.size(); ++i) {
            plot(target, top[i - 1], top[i], *shape.paint.fill, true);
        }
    }

    static void plot(const path::RasterTarget& target, path::PointF a, path::PointF b,
                     path::Rgba8 color, bool to_bottom = false) {
        if (a.x > b.x) {
            std::swap(a, b);
        }
        const auto first = static_cast<std::int64_t>(std::floor(a.x));
        const auto last = static_cast<std::int64_t>(std::floor(b.x));
        for (std::int64_t column = std::max<std::int64_t>(first, 0);
             column <= std::min<std::int64_t>(last, target.width - 1); ++column) {
            const double x0 = std::max<double>(a.x, static_cast<double>(column));
            const double x1 = std::min<double>(b.x, static_cast<double>(column) + 1.0);
            const auto y_at = [&](double x) {
                return b.x == a.x ? static_cast<double>(a.y)
                                  : a.y + (b.y - a.y) * (x - a.x) / (b.x - a.x);
            };
            const double y0 = y_at(x0);
            const double y1 = y_at(std::max(x0, x1));
            const auto row_first = static_cast<std::int64_t>(std::floor(std::min(y0, y1)));
            const auto row_last = to_bottom
                                      ? static_cast<std::int64_t>(target.height) - 1
                                      : static_cast<std::int64_t>(std::floor(std::max(y0, y1)));
            for (std::int64_t row = std::max<std::int64_t>(row_first, 0);
                 row <= std::min<std::int64_t>(row_last, target.height - 1); ++row) {
                std::uint8_t* out = target.pixels.data() +
                                    static_cast<std::size_t>(row) * target.stride_bytes +
                                    static_cast<std::size_t>(column) * 4U;
                out[0] = color.r;
                out[1] = color.g;
                out[2] = color.b;
                out[3] = color.a;
            }
        }
    }
};

// Accepts everything, touches nothing, never allocates: isolates the chart's own allocations.
class NoopRasterizer final : public path::PathRasterizer {
public:
    [[nodiscard]] std::string_view backend_name() const noexcept override {
        return "noop";
    }
    [[nodiscard]] std::expected<path::RasterStats, path::RasterError>
    rasterize(std::span<const path::PathShape> shapes, const path::RasterTarget&) override {
        ++calls;
        return path::RasterStats{static_cast<std::uint32_t>(shapes.size())};
    }
    std::uint32_t calls = 0;
};

} // namespace tessera::test::chart_line
