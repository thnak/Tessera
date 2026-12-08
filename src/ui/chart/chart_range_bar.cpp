// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_companion_text.hpp"
#include "tessera/ui/chart/chart_range_bar.hpp"
#include "tessera/ui/chart/chart_scale.hpp"
#include "tessera/ui/chart/chart_text.hpp"
#include "tessera/ui/chart/chart_time_axis.hpp"
#include "tessera/ui/chart/chart_time_view.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace tessera::ui::chart {

namespace path = tessera::rendering::path;
using tessera::rendering::rhi::Rect;

RangeAxisTicks range_axis_ticks(const RangeAxis& axis, double min, double max) {
    RangeAxisTicks out;
    if (axis.time) {
        const ChartTimeViewRepair repaired = chart_time_view_from_micros(min, max);
        const ChartZonedTimeTicks zt =
            chart_zoned_time_ticks(repaired.view, axis.zone, axis.tick_amount);
        for (const tessera::time::Instant t : zt.ticks) {
            out.values.push_back(static_cast<double>(t.micros()));
            out.labels.push_back(chart_time_label(t, axis.zone, zt.step.unit));
        }
        return out;
    }
    ChartNiceScale scale = chart_nice_scale(min, max, axis.tick_amount, false);
    if (axis.min && axis.max) { // forced: ticks divide the bounds evenly
        const int steps = std::clamp(axis.tick_amount, 2, 20) - 1;
        for (int i = 0; i <= steps; ++i) {
            out.values.push_back(i == steps ? max : min + (max - min) * i / steps);
        }
    } else {
        out.values = chart_nice_ticks(scale);
    }
    const int decimals = chart_tick_decimals(out.values);
    ChartNumberFormat f;
    f.decimals = decimals;
    for (double v : out.values) {
        out.labels.push_back(format_chart_number(v, f, decimals));
    }
    return out;
}

float range_value_to_pixel(const RangeBarLayout& layout, double value) noexcept {
    const double span = layout.max - layout.min;
    const double t = span > 0.0 ? (value - layout.min) / span : 0.5;
    return layout.horizontal ? layout.area.x + static_cast<float>(t) * layout.area.width
                             : layout.area.bottom() - static_cast<float>(t) * layout.area.height;
}

namespace {

struct Kept {
    std::size_t series;
    std::size_t item;
    std::size_t category;
    double start;
    double end;
};

} // namespace

RangeBarLayout layout_range_bars(const RangeBarData& data, const RangeBarOptions& options) {
    RangeBarLayout out;
    out.horizontal = options.horizontal;
    out.time = options.axis.time;
    out.area = options.area;
    const std::size_t cats = data.categories.size();
    std::vector<Kept> kept;
    double lo = std::numeric_limits<double>::infinity();
    double hi = -lo;
    for (std::size_t s = 0; s < data.series.size(); ++s) {
        for (std::size_t i = 0; i < data.series[s].items.size(); ++i) {
            const RangeBarItem& it = data.series[s].items[i];
            const std::string where =
                "series[" + std::to_string(s) + "].items[" + std::to_string(i) + "]";
            if (!std::isfinite(it.start) || !std::isfinite(it.end)) {
                out.diagnostics.push_back({options.axis.time ? kMatrixTime : kMatrixData, where,
                                           "start and end must be finite; the item is skipped"});
                continue;
            }
            if (it.category >= cats) {
                out.diagnostics.push_back(
                    {kMatrixData, where,
                     "the item names a category that does not exist; it is skipped"});
                continue;
            }
            double a = it.start;
            double b = it.end;
            if (a > b) {
                out.diagnostics.push_back(
                    {kMatrixRange, where, "start is after end; they are swapped"});
                std::swap(a, b);
            }
            kept.push_back({s, i, it.category, a, b});
            lo = std::min(lo, a);
            hi = std::max(hi, b);
        }
    }
    if (!(lo <= hi)) {
        lo = 0.0;
        hi = 1.0;
    }
    if (options.axis.min && std::isfinite(*options.axis.min)) {
        lo = *options.axis.min;
    }
    if (options.axis.max && std::isfinite(*options.axis.max)) {
        hi = *options.axis.max;
    }
    if (lo > hi) {
        out.diagnostics.push_back(
            {kMatrixRange, "axis.min", "the forced min is above the max; they are swapped"});
        std::swap(lo, hi);
    }
    if (options.axis.time) {
        const ChartTimeViewRepair repaired = chart_time_view_from_micros(lo, hi);
        if (repaired.diagnostic) {
            out.diagnostics.push_back(
                {kMatrixTime, "axis", "the time domain was repaired to a valid view"});
        }
        out.min = static_cast<double>(repaired.view.origin.micros());
        out.max = static_cast<double>(repaired.view.end().micros());
    } else if (options.axis.min && options.axis.max) {
        out.min = lo;
        out.max = hi > lo ? hi : lo + 1.0;
    } else {
        const ChartNiceScale scale = chart_nice_scale(lo, hi, options.axis.tick_amount, false);
        out.min = options.axis.min ? lo : scale.min;
        out.max = options.axis.max ? hi : scale.max;
        if (!(out.max > out.min)) {
            out.max = out.min + 1.0;
        }
    }
    out.ticks = range_axis_ticks(options.axis, out.min, out.max);

    // Lane assignment per category.
    out.lanes.assign(cats, 1);
    std::vector<std::size_t> lane_of(kept.size(), 0);
    if (options.mode == RangeBarMode::Grouped) {
        for (std::size_t k = 0; k < kept.size(); ++k) {
            lane_of[k] = kept[k].series;
        }
        std::fill(out.lanes.begin(), out.lanes.end(), std::max<std::size_t>(1, data.series.size()));
    } else if (options.mode == RangeBarMode::Lanes) {
        std::vector<std::vector<std::size_t>> by_cat(cats);
        for (std::size_t k = 0; k < kept.size(); ++k) {
            by_cat[kept[k].category].push_back(k);
        }
        for (std::size_t c = 0; c < cats; ++c) {
            auto& ids = by_cat[c];
            std::stable_sort(ids.begin(), ids.end(), [&](std::size_t a, std::size_t b) {
                return kept[a].start < kept[b].start;
            });
            std::vector<double> lane_end;
            for (std::size_t k : ids) {
                std::size_t lane = 0;
                while (lane < lane_end.size() && lane_end[lane] > kept[k].start) {
                    ++lane;
                }
                if (lane == lane_end.size()) {
                    lane_end.push_back(kept[k].end);
                } else {
                    lane_end[lane] = kept[k].end;
                }
                lane_of[k] = lane;
            }
            out.lanes[c] = std::max<std::size_t>(1, lane_end.size());
        }
    }

    const Rect a = options.area;
    const float slot =
        cats == 0 ? 0.0f : (options.horizontal ? a.height : a.width) / static_cast<float>(cats);
    for (std::size_t c = 0; c < cats; ++c) {
        out.bands.push_back(options.horizontal
                                ? Rect{a.x, a.y + slot * static_cast<float>(c), a.width, slot}
                                : Rect{a.x + slot * static_cast<float>(c), a.y, slot, a.height});
    }
    const float frac =
        std::isfinite(options.bar_size) ? std::clamp(options.bar_size, 0.05f, 1.0f) : 0.7f;
    for (std::size_t k = 0; k < kept.size(); ++k) {
        const Kept& e = kept[k];
        RangeBarGlyph g;
        g.series = e.series;
        g.item = e.item;
        g.category = e.category;
        g.lane = lane_of[k];
        g.start = std::clamp(e.start, out.min, out.max);
        g.end = std::clamp(e.end, out.min, out.max);
        g.clipped_start = e.start < out.min;
        g.clipped_end = e.end > out.max;
        if (e.end < out.min || e.start > out.max) {
            out.diagnostics.push_back(
                {kMatrixRange,
                 "series[" + std::to_string(e.series) + "].items[" + std::to_string(e.item) + "]",
                 "the item lies outside the axis domain; it is skipped"});
            continue;
        }
        const Rect& band = out.bands[e.category];
        const float lanes = static_cast<float>(out.lanes[e.category]);
        const float lane_size = (options.horizontal ? band.height : band.width) / lanes;
        const float thick = lane_size * frac;
        const float offset = lane_size * static_cast<float>(g.lane) + (lane_size - thick) * 0.5f;
        const float p0 = range_value_to_pixel(out, g.start);
        const float p1 = range_value_to_pixel(out, g.end);
        float lo_px = std::min(p0, p1);
        float len = std::fabs(p1 - p0);
        if (len < options.min_length) {
            lo_px -= (options.min_length - len) * 0.5f;
            len = options.min_length;
        }
        g.rect = options.horizontal ? Rect{lo_px, band.y + offset, len, thick}
                                    : Rect{band.x + offset, lo_px, thick, len};
        out.bars.push_back(g);
    }
    return out;
}

std::size_t range_bar_at(const RangeBarLayout& layout, path::PointF point) noexcept {
    for (std::size_t i = layout.bars.size(); i-- > 0;) {
        if (layout.bars[i].rect.contains(point.x, point.y)) {
            return i;
        }
    }
    return kMatrixNone;
}

} // namespace tessera::ui::chart
