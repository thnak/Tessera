// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_boxplot.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace tessera::ui::chart {

namespace path = tessera::rendering::path;
using tessera::rendering::rhi::Rect;

namespace {

double quantile(const std::vector<double>& sorted, double p) noexcept {
    const double pos = p * static_cast<double>(sorted.size() - 1);
    const auto lo = static_cast<std::size_t>(std::floor(pos));
    const std::size_t hi = std::min(sorted.size() - 1, lo + 1);
    const double frac = pos - static_cast<double>(lo);
    return sorted[lo] + (sorted[hi] - sorted[lo]) * frac;
}

} // namespace

std::optional<BoxPlotSummary> summarize_boxplot(std::span<const double> samples, double whisker_k) {
    std::vector<double> v;
    v.reserve(samples.size());
    for (double s : samples) {
        if (std::isfinite(s)) {
            v.push_back(s);
        }
    }
    if (v.empty()) {
        return std::nullopt;
    }
    std::sort(v.begin(), v.end());
    BoxPlotSummary out;
    out.count = v.size();
    out.q1 = quantile(v, 0.25);
    out.median = quantile(v, 0.5);
    out.q3 = quantile(v, 0.75);
    const double k = std::isfinite(whisker_k) && whisker_k >= 0.0 ? whisker_k : 1.5;
    const double iqr = out.q3 - out.q1;
    const double lo_fence = out.q1 - k * iqr;
    const double hi_fence = out.q3 + k * iqr;
    out.min = out.q1;
    out.max = out.q3;
    for (double s : v) {
        if (s < lo_fence || s > hi_fence) {
            out.outliers.push_back(s);
        } else {
            out.min = std::min(out.min, s);
            out.max = std::max(out.max, s);
        }
    }
    return out;
}

bool boxplot_summary_valid(const BoxPlotSummary& s) noexcept {
    return std::isfinite(s.min) && std::isfinite(s.q1) && std::isfinite(s.median) &&
           std::isfinite(s.q3) && std::isfinite(s.max) && s.min <= s.q1 && s.q1 <= s.median &&
           s.median <= s.q3 && s.q3 <= s.max;
}

float boxplot_value_to_pixel(const BoxPlotLayout& layout, double value) noexcept {
    const double span = layout.scale.max - layout.scale.min;
    const double t = span > 0.0 ? (value - layout.scale.min) / span : 0.5;
    if (layout.horizontal) {
        return layout.area.x + static_cast<float>(t) * layout.area.width;
    }
    return layout.area.bottom() - static_cast<float>(t) * layout.area.height;
}

BoxPlotLayout layout_boxplot(const std::vector<BoxPlotGroup>& groups,
                             const BoxPlotOptions& options) {
    BoxPlotLayout out;
    out.horizontal = options.horizontal;
    out.area = options.area;
    out.group_count = groups.size();
    std::vector<std::optional<BoxPlotSummary>> sums(groups.size());
    double lo = std::numeric_limits<double>::infinity();
    double hi = -std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < groups.size(); ++i) {
        const BoxPlotGroup& g = groups[i];
        if (g.summary) {
            if (boxplot_summary_valid(*g.summary)) {
                sums[i] = g.summary;
            } else {
                out.diagnostics.push_back({kMatrixData, "groups[" + std::to_string(i) + "].summary",
                                           "a summary needs finite min <= q1 <= median <= q3 <= "
                                           "max; the group is skipped"});
            }
        } else {
            sums[i] = summarize_boxplot(g.samples, options.whisker_k);
            if (!sums[i]) {
                out.diagnostics.push_back({kMatrixData, "groups[" + std::to_string(i) + "].samples",
                                           "the group has no finite sample; it is skipped"});
            }
        }
        if (sums[i]) {
            lo = std::min(lo, sums[i]->min);
            hi = std::max(hi, sums[i]->max);
            if (!sums[i]->outliers.empty()) {
                lo = std::min(lo, sums[i]->outliers.front());
                hi = std::max(hi, sums[i]->outliers.back());
            }
        }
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
    const bool forced = options.min && options.max;
    if (forced && hi > lo) {
        // Forced bounds are kept exactly; the ticks divide them evenly.
        const int steps = std::clamp(options.tick_amount, 2, 20) - 1;
        out.scale = ChartNiceScale{lo, hi, (hi - lo) / steps, 0, steps + 1};
        for (int i = 0; i <= steps; ++i) {
            out.ticks.push_back(i == steps ? hi : lo + (hi - lo) * i / steps);
        }
    } else {
        out.scale = chart_nice_scale(lo, hi, options.tick_amount, false);
        out.ticks = chart_nice_ticks(out.scale);
    }

    const std::size_t n = groups.size();
    if (n == 0) {
        return out;
    }
    const float ratio =
        std::isfinite(options.box_width) ? std::clamp(options.box_width, 0.05f, 1.0f) : 0.5f;
    const Rect a = options.area;
    const float slot = (options.horizontal ? a.height : a.width) / static_cast<float>(n);
    for (std::size_t i = 0; i < n; ++i) {
        if (!sums[i]) {
            continue;
        }
        BoxPlotGlyph g;
        g.group = i;
        g.summary = *sums[i];
        g.width = slot * ratio;
        const float start = (options.horizontal ? a.y : a.x) + slot * static_cast<float>(i);
        g.center = start + slot * 0.5f;
        g.p_min = boxplot_value_to_pixel(out, g.summary.min);
        g.p_q1 = boxplot_value_to_pixel(out, g.summary.q1);
        g.p_median = boxplot_value_to_pixel(out, g.summary.median);
        g.p_q3 = boxplot_value_to_pixel(out, g.summary.q3);
        g.p_max = boxplot_value_to_pixel(out, g.summary.max);
        for (double o : g.summary.outliers) {
            g.p_outliers.push_back(boxplot_value_to_pixel(out, o));
        }
        const float half = g.width * 0.5f;
        if (options.horizontal) {
            g.box = Rect{std::min(g.p_q1, g.p_q3), g.center - half, std::fabs(g.p_q3 - g.p_q1),
                         g.width};
            g.band = Rect{a.x, start, a.width, slot};
        } else {
            g.box = Rect{g.center - half, std::min(g.p_q1, g.p_q3), g.width,
                         std::fabs(g.p_q3 - g.p_q1)};
            g.band = Rect{start, a.y, slot, a.height};
        }
        out.glyphs.push_back(std::move(g));
    }
    return out;
}

std::size_t boxplot_glyph_at(const BoxPlotLayout& layout, path::PointF point) noexcept {
    for (std::size_t i = 0; i < layout.glyphs.size(); ++i) {
        if (layout.glyphs[i].band.contains(point.x, point.y)) {
            return i;
        }
    }
    return kMatrixNone;
}

} // namespace tessera::ui::chart
