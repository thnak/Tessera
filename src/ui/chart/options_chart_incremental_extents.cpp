// SPDX-License-Identifier: MIT
//
// The running extents behind an options-chart append (see options_chart_incremental.hpp): the
// folded per-series min/max (and, for stacked bars, per-category sums) an append updates instead
// of rescanning the data, and the guard that decides whether the append kept the held scale.

#include "options_chart_incremental.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace tessera::ui::chart::detail {
namespace {

bool scatter_like(const ChartSpec& spec) noexcept {
    return spec.type == ChartType::Scatter || spec.type == ChartType::Bubble;
}

bool stacked_bars(const ChartSpec& spec) noexcept {
    return spec.options.bar.stacked && spec.options.bar.stack_type != ChartStackType::Full;
}

bool full_stacked(const ChartSpec& spec) noexcept {
    return spec.options.bar.stacked && spec.options.bar.stack_type == ChartStackType::Full;
}

std::size_t category_count(const ChartSpec& spec) noexcept {
    std::size_t categories = spec.options.xaxis.categories.size();
    for (const ChartSeriesSpec& s : spec.series) {
        categories = std::max(categories, s.data.size());
    }
    return categories;
}

} // namespace

SpecExtents spec_extents(const ChartSpec& spec) {
    SpecExtents out;
    const std::size_t count = spec.series.size();
    if (scatter_like(spec)) {
        out.xs.resize(count);
        out.ys.resize(count);
        const bool bubble = spec.type == ChartType::Bubble;
        if (bubble) {
            out.zs.resize(count);
        }
        for (std::size_t s = 0; s < count; ++s) {
            for (const ChartScatterPoint& p : spec.series[s].points) {
                if (std::isfinite(p.x) && std::isfinite(p.y)) {
                    out.xs[s].add(p.x);
                    out.ys[s].add(p.y);
                    if (bubble) {
                        out.zs[s].add(p.z);
                    }
                }
            }
        }
        return out;
    }
    out.categories = category_count(spec);
    out.data.resize(count);
    const bool stacked = stacked_bars(spec);
    if (stacked) {
        for (SeriesExtent& e : out.data) {
            e.cat_pos.assign(out.categories, 0.0);
            e.cat_neg.assign(out.categories, 0.0);
        }
    }
    for (std::size_t s = 0; s < count; ++s) {
        SeriesExtent& e = out.data[s];
        const std::vector<double>& data = spec.series[s].data;
        for (std::size_t c = 0; c < data.size(); ++c) {
            const double v = data[c];
            e.add(v);
            if (stacked && std::isfinite(v)) {
                (v >= 0.0 ? e.cat_pos[c] : e.cat_neg[c]) += v;
            }
        }
    }
    return out;
}

bool append_keeps_extents(const SpecExtents& held, const ChartSpec& spec, const ChartAppend& append,
                          const ChartAppendEffect& effect,
                          const OptionsChartScene& scene) noexcept {
    if (effect.dropped > 0 || effect.count == 0 || chart_is_composed(spec)) {
        return false;
    }
    if (scatter_like(spec)) {
        const bool bubble = spec.type == ChartType::Bubble;
        const std::size_t s = effect.series;
        if (s >= held.xs.size() || s >= held.ys.size() || (bubble && s >= held.zs.size())) {
            return false;
        }
        // The new points must stay inside the held nice domains (scene.x_min..x_max,
        // value_min..value_max): inside them, the rebuilt scale is the held scale. A bubble's
        // radius additionally reads the z extent across every series, so a finite z outside the
        // held union rescales every mark and is a rebuild.
        for (const ChartScatterPoint& p : append.points) {
            if (std::isfinite(p.x) && std::isfinite(p.y)) {
                if (p.x < scene.x_min || p.x > scene.x_max || p.y < scene.value_min ||
                    p.y > scene.value_max) {
                    return false;
                }
                if (bubble && std::isfinite(p.z)) {
                    // The builder's z domain is the union over every series, so p.z must stay
                    // inside that union (union across series, not inside each series' extent).
                    bool any = false;
                    double lo = 0.0;
                    double hi = 0.0;
                    for (std::size_t t = 0; t < held.zs.size(); ++t) {
                        const SeriesExtent& z = held.zs[t];
                        if (!z.empty) {
                            if (!any) {
                                lo = z.lo;
                                hi = z.hi;
                                any = true;
                            } else {
                                lo = std::min(lo, z.lo);
                                hi = std::max(hi, z.hi);
                            }
                        }
                    }
                    if (any && (p.z < lo || p.z > hi)) {
                        return false;
                    }
                }
            }
        }
        return true;
    }
    const std::size_t s = effect.series;
    if (s >= held.data.size()) {
        return false;
    }
    // Category charts: the nice domain of the held scene is the bar. A value inside it keeps
    // the scale by construction (the scale is built from the extent, and an interior value
    // cannot move the extent past a tick boundary the scale already covers). Forced axis
    // bounds (yaxis.min/max) make the domain independent of the data, which the same test
    // covers: the domain is the forced range either way.
    for (const double v : append.values) {
        if (std::isfinite(v) && (v < scene.value_min || v > scene.value_max)) {
            return false;
        }
    }
    if (spec.type != ChartType::Bar) {
        return true; // line and area read the value extent directly
    }
    if (full_stacked(spec)) {
        // The domain is [-1, 1] exactly when some finite value is negative (plus the baseline);
        // an all-non-negative held chart grows its -1 end only on a negative append.
        bool any_negative = false;
        bool domain_negative = scene.value_min < 0.0;
        for (const SeriesExtent& e : held.data) {
            any_negative = any_negative || (!e.empty && e.lo < 0.0);
        }
        if (!any_negative && !domain_negative) {
            for (const double v : append.values) {
                if (std::isfinite(v) && v < 0.0) {
                    return false;
                }
            }
        }
        return true;
    }
    if (stacked_bars(spec)) {
        // The extent is the per-category positive/negative sums: a value into an existing
        // category must not push that category's sum outside the held domain (a new category's
        // sums are checked against the same domain).
        for (std::size_t i = 0; i < append.values.size(); ++i) {
            const double v = append.values[i];
            if (!std::isfinite(v)) {
                continue;
            }
            const std::size_t c = effect.first + i;
            double pos = 0.0;
            double neg = 0.0;
            for (std::size_t t = 0; t < spec.series.size(); ++t) {
                double w = std::numeric_limits<double>::quiet_NaN();
                if (t == s) {
                    w = v;
                } else if (c < spec.series[t].data.size()) {
                    w = spec.series[t].data[c];
                }
                if (std::isfinite(w)) {
                    (w >= 0.0 ? pos : neg) += w;
                }
            }
            if (pos > scene.value_max || neg < scene.value_min) {
                return false;
            }
        }
        return true;
    }
    return true;
}

void fold_append_extents(SpecExtents& held, const ChartSpec& spec, const ChartAppend& append,
                         const ChartAppendEffect& effect) {
    if (scatter_like(spec)) {
        const std::size_t s = effect.series;
        const bool bubble = spec.type == ChartType::Bubble;
        for (const ChartScatterPoint& p : append.points) {
            if (std::isfinite(p.x) && std::isfinite(p.y)) {
                held.xs[s].add(p.x);
                held.ys[s].add(p.y);
                if (bubble) {
                    held.zs[s].add(p.z);
                }
            }
        }
        return;
    }
    held.categories = category_count(spec);
    SeriesExtent& e = held.data[effect.series];
    if (stacked_bars(spec)) {
        if (e.cat_pos.size() < held.categories) {
            e.cat_pos.resize(held.categories, 0.0);
            e.cat_neg.resize(held.categories, 0.0);
        }
        for (std::size_t i = 0; i < append.values.size(); ++i) {
            const double v = append.values[i];
            if (std::isfinite(v)) {
                (v >= 0.0 ? e.cat_pos[effect.first + i] : e.cat_neg[effect.first + i]) += v;
            }
        }
    }
    for (const double v : append.values) {
        e.add(v);
    }
}

} // namespace tessera::ui::chart::detail
