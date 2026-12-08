// SPDX-License-Identifier: MIT

#include "stock_chart_internal.hpp"
#include "tessera/ui/chart/chart_curve.hpp"
#include "tessera/ui/chart/chart_shape.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart::stock_detail {
namespace {

constexpr float kStemWidth = 1.5f;
constexpr float kHollowStroke = 1.5f;
constexpr std::uint8_t kVolumeAlpha = 140;

void add_vertical(path::Path& out, float x, float y0, float y1) {
    if (y1 > y0) {
        add_rect(out, {std::floor(x), y0, 1.0f, y1 - y0});
    }
}

void add_stem(path::Path& out, float x, float y0, float y1) {
    add_rect(out, {x - 0.5f * kStemWidth, y0, kStemWidth, std::max(y1 - y0, 1.0f)});
}

void add_tick(path::Path& out, float x0, float x1, float y) {
    add_rect(out, {x0, y - 0.5f * kStemWidth, x1 - x0, kStemWidth});
}

} // namespace

path::PathShape fill_shape(path::Rgba8 color) {
    path::PathShape shape;
    shape.paint.fill = color;
    return shape;
}

path::PathShape stroke_shape(path::Rgba8 color, float width) {
    path::PathShape shape;
    path::StrokeStyle stroke;
    stroke.color = color;
    stroke.width = width;
    stroke.join = path::LineJoin::round;
    shape.paint.stroke = stroke;
    return shape;
}

path::Rgba8 with_alpha(path::Rgba8 color, std::uint8_t alpha) noexcept {
    color.a = alpha;
    return color;
}

void add_rect(path::Path& out, const Rect& rect) {
    append_rounded_rect(out, rect, {});
}

void add_rule(path::Path& out, const Rect& pane, float at, bool horizontal,
              std::span<const float> pattern) {
    const float length = horizontal ? pane.width : pane.height;
    const float snapped = std::floor(at);
    for (const ChartDashSpan& span : dash_spans(length, pattern)) {
        const float w = span.to - span.from;
        add_rect(out, horizontal ? Rect{pane.x + span.from, snapped, w, 1.0f}
                                 : Rect{snapped, pane.y + span.from, 1.0f, w});
    }
}

void add_runs(path::Path& out, std::span<const float> xs, std::span<const float> ys) {
    const std::size_t count = std::min(xs.size(), ys.size());
    std::size_t i = 0;
    while (i < count) {
        if (std::isnan(ys[i])) {
            ++i;
            continue;
        }
        std::size_t end = i;
        while (end < count && !std::isnan(ys[end])) {
            ++end;
        }
        if (end - i >= 2) {
            out.segments.push_back({path::SegmentKind::move_to, {xs[i], ys[i]}, {}, {}});
            for (std::size_t k = i + 1; k < end; ++k) {
                out.segments.push_back({path::SegmentKind::line_to, {xs[k], ys[k]}, {}, {}});
            }
        }
        i = end;
    }
}

void add_bands(path::Path& out, std::span<const float> xs, std::span<const float> upper,
               std::span<const float> lower) {
    const std::size_t count = std::min({xs.size(), upper.size(), lower.size()});
    std::size_t i = 0;
    while (i < count) {
        if (std::isnan(upper[i]) || std::isnan(lower[i])) {
            ++i;
            continue;
        }
        std::size_t end = i;
        while (end < count && !std::isnan(upper[end]) && !std::isnan(lower[end])) {
            ++end;
        }
        if (end - i >= 2) {
            out.segments.push_back({path::SegmentKind::move_to, {xs[i], upper[i]}, {}, {}});
            for (std::size_t k = i + 1; k < end; ++k) {
                out.segments.push_back({path::SegmentKind::line_to, {xs[k], upper[k]}, {}, {}});
            }
            for (std::size_t k = end; k-- > i;) {
                out.segments.push_back({path::SegmentKind::line_to, {xs[k], lower[k]}, {}, {}});
            }
            out.segments.push_back({path::SegmentKind::close, {}, {}, {}});
        }
        i = end;
    }
}

std::vector<path::PathShape> candle_shapes(std::span<const StockCandle> candles,
                                           const StockChartPalette& palette) {
    path::PathShape lines_down = fill_shape(palette.down); // wicks and stems
    path::PathShape lines_up = fill_shape(palette.up);
    path::PathShape filled_down = fill_shape(palette.down); // bodies and ticks
    path::PathShape filled_up = fill_shape(palette.up);
    path::PathShape hollow_up = stroke_shape(palette.up, kHollowStroke);
    for (const StockCandle& c : candles) {
        path::Path& lines = c.up ? lines_up.path : lines_down.path;
        path::Path& filled = c.up ? filled_up.path : filled_down.path;
        if (c.glyph == StockGlyph::Ohlc) {
            add_stem(lines, c.stem.a.x, c.stem.a.y, c.stem.b.y);
            add_tick(filled, c.open_tick.a.x, c.open_tick.b.x, c.open_tick.a.y);
            add_tick(filled, c.close_tick.a.x, c.close_tick.b.x, c.close_tick.a.y);
            continue;
        }
        add_vertical(lines, c.x, c.wick_upper.a.y, c.wick_upper.b.y);
        add_vertical(lines, c.x, c.wick_lower.a.y, c.wick_lower.b.y);
        const Rect& b = c.body;
        const float inset = 0.5f * kHollowStroke;
        if (c.hollow && b.width >= 3.0f && b.height >= 3.0f) {
            add_rect(hollow_up.path,
                     {b.x + inset, b.y + inset, b.width - 2.0f * inset, b.height - 2.0f * inset});
        } else {
            add_rect(filled, b);
        }
    }
    std::vector<path::PathShape> out;
    for (path::PathShape* shape : {&lines_down, &lines_up, &filled_down, &filled_up, &hollow_up}) {
        if (!shape->path.segments.empty()) {
            out.push_back(std::move(*shape));
        }
    }
    return out;
}

std::vector<path::PathShape> volume_shapes(std::span<const StockVolumeBar> bars,
                                           const StockChartPalette& palette) {
    path::PathShape down = fill_shape(with_alpha(palette.down, kVolumeAlpha));
    path::PathShape up = fill_shape(with_alpha(palette.up, kVolumeAlpha));
    for (const StockVolumeBar& v : bars) {
        add_rect(v.up ? up.path : down.path, v.rect);
    }
    std::vector<path::PathShape> out;
    for (path::PathShape* shape : {&down, &up}) {
        if (!shape->path.segments.empty()) {
            out.push_back(std::move(*shape));
        }
    }
    return out;
}

} // namespace tessera::ui::chart::stock_detail
