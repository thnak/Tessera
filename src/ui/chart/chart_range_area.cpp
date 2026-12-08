// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_range_area.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace tessera::ui::chart {

namespace path = tessera::rendering::path;

float range_area_value_to_pixel(const RangeAreaLayout& layout, double value) noexcept {
    const double span = layout.scale.max - layout.scale.min;
    const double t = span > 0.0 ? (value - layout.scale.min) / span : 0.5;
    return layout.area.bottom() - static_cast<float>(t) * layout.area.height;
}

RangeAreaLayout layout_range_area(const RangeAreaData& data, const RangeAreaOptions& options) {
    RangeAreaLayout out;
    out.area = options.area;
    out.series = data.series.size();
    std::size_t cats = data.categories.size();
    for (const RangeAreaSeries& s : data.series) {
        cats = std::max({cats, s.low.size(), s.high.size()});
    }
    out.categories = cats;
    double lo = std::numeric_limits<double>::infinity();
    double hi = -lo;
    std::size_t gaps = 0;
    for (const RangeAreaSeries& s : data.series) {
        for (std::size_t i = 0; i < cats; ++i) {
            const bool ok = i < s.low.size() && i < s.high.size() && std::isfinite(s.low[i]) &&
                            std::isfinite(s.high[i]);
            if (!ok) {
                ++gaps;
                continue;
            }
            lo = std::min({lo, s.low[i], s.high[i]});
            hi = std::max({hi, s.low[i], s.high[i]});
        }
    }
    if (gaps > 0) {
        out.diagnostics.push_back(
            {kMatrixData, "series", "a missing or non-finite low or high is a gap in the band"});
    }
    if (!(lo <= hi)) {
        lo = 0.0;
        hi = 1.0;
    }
    if (options.min && std::isfinite(*options.min)) {
        lo = *options.min;
    }
    if (options.max && std::isfinite(*options.max)) {
        hi = *options.max;
    }
    if (lo > hi) {
        out.diagnostics.push_back(
            {kMatrixRange, "options.min", "the forced min is above the max; they are swapped"});
        std::swap(lo, hi);
    }
    if (options.min && options.max && hi > lo) {
        const int steps = std::clamp(options.tick_amount, 2, 20) - 1;
        out.scale = ChartNiceScale{lo, hi, (hi - lo) / steps, 0, steps + 1};
        for (int i = 0; i <= steps; ++i) {
            out.ticks.push_back(i == steps ? hi : lo + (hi - lo) * i / steps);
        }
    } else {
        out.scale = chart_nice_scale(lo, hi, options.tick_amount, false);
        out.ticks = chart_nice_ticks(out.scale);
    }
    const path::PointF origin{options.area.x, options.area.y};
    for (std::size_t i = 0; i < cats; ++i) {
        out.x.push_back(cats == 1 ? origin.x + options.area.width * 0.5f
                                  : origin.x + options.area.width * static_cast<float>(i) /
                                                   static_cast<float>(cats - 1));
    }
    for (std::size_t s = 0; s < data.series.size(); ++s) {
        const RangeAreaSeries& ser = data.series[s];
        for (std::size_t i = 0; i < cats; ++i) {
            if (!(i < ser.low.size() && i < ser.high.size() && std::isfinite(ser.low[i]) &&
                  std::isfinite(ser.high[i]))) {
                continue;
            }
            RangeAreaPoint p;
            p.series = s;
            p.index = i;
            p.low = std::min(ser.low[i], ser.high[i]);
            p.high = std::max(ser.low[i], ser.high[i]);
            p.x = out.x[i];
            p.y_low = range_area_value_to_pixel(out, p.low);
            p.y_high = range_area_value_to_pixel(out, p.high);
            out.points.push_back(p);
        }
    }
    return out;
}

namespace {

// Splits one series' points into runs of consecutive category indices.
template<class Fn> void for_each_run(const std::vector<RangeAreaPoint>& points, Fn&& fn) {
    std::size_t begin = 0;
    for (std::size_t i = 1; i <= points.size(); ++i) {
        if (i == points.size() || points[i].index != points[i - 1].index + 1) {
            fn(begin, i);
            begin = i;
        }
    }
}

std::vector<path::PointF> curve_points(const std::vector<path::PointF>& pts, ChartCurve curve,
                                       int steps) {
    if (pts.size() < 2) {
        return pts;
    }
    const auto segments = build_curve_path(pts, curve);
    auto runs = flatten_segments(segments, steps);
    return runs.empty() ? pts : std::move(runs.front());
}

} // namespace

std::vector<std::vector<path::PointF>>
range_area_polygons(const std::vector<RangeAreaPoint>& points, ChartCurve curve, int steps) {
    std::vector<std::vector<path::PointF>> out;
    for_each_run(points, [&](std::size_t a, std::size_t b) {
        std::vector<path::PointF> upper;
        std::vector<path::PointF> lower;
        for (std::size_t i = a; i < b; ++i) {
            upper.push_back({points[i].x, points[i].y_high});
            lower.push_back({points[i].x, points[i].y_low});
        }
        auto poly = curve_points(upper, curve, steps);
        auto back = curve_points(lower, curve, steps);
        poly.insert(poly.end(), back.rbegin(), back.rend());
        out.push_back(std::move(poly));
    });
    return out;
}

std::vector<std::vector<path::PointF>>
range_area_midlines(const std::vector<RangeAreaPoint>& points, ChartCurve curve, int steps) {
    std::vector<std::vector<path::PointF>> out;
    for_each_run(points, [&](std::size_t a, std::size_t b) {
        std::vector<path::PointF> mid;
        for (std::size_t i = a; i < b; ++i) {
            mid.push_back({points[i].x, (points[i].y_high + points[i].y_low) * 0.5f});
        }
        out.push_back(curve_points(mid, curve, steps));
    });
    return out;
}

std::size_t range_area_category_at(const RangeAreaLayout& layout, float x) noexcept {
    if (layout.x.empty()) {
        return kMatrixNone;
    }
    std::size_t best = 0;
    for (std::size_t i = 1; i < layout.x.size(); ++i) {
        if (std::fabs(layout.x[i] - x) < std::fabs(layout.x[best] - x)) {
            best = i;
        }
    }
    return best;
}

} // namespace tessera::ui::chart
