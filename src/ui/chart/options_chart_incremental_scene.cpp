// SPDX-License-Identifier: MIT
//
// The scene refill behind an options-chart append (see options_chart_incremental.hpp): the
// appended range's rects, marks and points recomputed into the held scene's buffers at the same
// plot and domain, with the builders' arithmetic step for step.

#include "options_chart_incremental.hpp"
#include "tessera/ui/chart/chart_scatter_layout.hpp"
#include "tessera/ui/chart/chart_shape.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

namespace tessera::ui::chart::detail {
namespace {

using rendering::rhi::Rect;

bool stacked_bars(const ChartSpec& spec) noexcept {
    return spec.options.bar.stacked && spec.options.bar.stack_type != ChartStackType::Full;
}

bool full_stacked(const ChartSpec& spec) noexcept {
    return spec.options.bar.stacked && spec.options.bar.stack_type == ChartStackType::Full;
}

double sample_of(const ChartSpec& spec, std::size_t s, std::size_t c) noexcept {
    const std::vector<double>& data = spec.series[s].data;
    return c < data.size() ? data[c] : std::numeric_limits<double>::quiet_NaN();
}

ChartBarMode bar_mode(const ChartSpec& spec) noexcept {
    return full_stacked(spec)   ? ChartBarMode::Stacked100
           : stacked_bars(spec) ? ChartBarMode::Stacked
                                : ChartBarMode::Grouped;
}

// chart_bar_layout.cpp's value_pixel at the held scene's domain (the baseline is value 0; the
// layout input's baseline field is 0 by default in the builder, clamped inside).
float value_pixel(const OptionsChartScene& scene, bool vertical, double v) noexcept {
    const double t = (std::clamp(v, scene.value_min, scene.value_max) - scene.value_min) /
                     (scene.value_max - scene.value_min);
    if (vertical) {
        return scene.plot.bottom() - static_cast<float>(t) * scene.plot.height;
    }
    return scene.plot.x + static_cast<float>(t) * scene.plot.width;
}

// chart_bar_layout.cpp's per-category pass for one (series, category), at the runs the caller
// formed. Returns false for a gap (a non-finite value draws no bar, and does not move a run).
bool bar_rect_at(const ChartSpec& spec, const OptionsChartScene& scene, ChartBarMode mode,
                 std::size_t s, std::size_t c, double total, double pos_run, double neg_run,
                 float band_start, float band_size, double& next_pos, double& next_neg,
                 ChartBarRect& out) noexcept {
    const double value = sample_of(spec, s, c);
    next_pos = pos_run;
    next_neg = neg_run;
    if (!std::isfinite(value)) {
        return false;
    }
    const bool vertical = !spec.options.bar.horizontal;
    const bool grouped = mode == ChartBarMode::Grouped;
    const float padding = std::clamp(1.0f - spec.options.bar.column_width / 100.0f, 0.0f, 0.95f);
    const float gap = std::clamp(spec.options.bar.group_gap, 0.0f, 0.95f);
    const float usable = band_size * (1.0f - padding);
    const float slot = grouped ? usable / static_cast<float>(spec.series.size()) : usable;
    const float bar = slot * (1.0f - (grouped ? gap : 0.0f));
    const double base = std::clamp(0.0, scene.value_min, scene.value_max);
    double from = base;
    double to = value;
    if (!grouped) {
        const double v =
            mode == ChartBarMode::Stacked100 ? (total > 0.0 ? value / total : 0.0) : value;
        double& run = v >= 0.0 ? pos_run : neg_run;
        from = run;
        to = run + v;
        run = to;
        next_pos = pos_run;
        next_neg = neg_run;
    }
    const float cat_start = band_start + (band_size - usable) * 0.5f +
                            (grouped ? slot * static_cast<float>(s) + (slot - bar) * 0.5f : 0.0f);
    const float a = value_pixel(scene, vertical, from);
    const float b = value_pixel(scene, vertical, to);
    const float lo = std::min(a, b);
    const float len = std::abs(a - b);
    out.rect = vertical ? Rect{cat_start, lo, bar, len} : Rect{lo, cat_start, len, bar};
    out.series = s;
    out.category = c;
    out.value = value;
    out.from = from;
    out.to = to;
    const float mid = cat_start + bar * 0.5f;
    out.anchor = vertical ? path::PointF{mid, b} : path::PointF{b, mid};
    return true;
}

// chart_bar_layout.cpp's chart_category_band at the new count.
ChartBand band_at(const OptionsChartScene& scene, const ChartSpec& spec, std::size_t categories,
                  std::size_t c) noexcept {
    const bool vertical = !spec.options.bar.horizontal;
    const float extent = vertical ? scene.plot.width : scene.plot.height;
    const float origin = vertical ? scene.plot.x : scene.plot.y;
    const float size = extent / static_cast<float>(categories);
    return {origin + size * static_cast<float>(c), size};
}

// The plain bar fill only: solid at full opacity. Gradient, pattern and translucent fills build
// one shape per bar, and are rebuilt by the full path.
bool bar_fill_is_plain(const ChartSpec& spec) noexcept {
    return spec.options.fill.type == ChartFillType::Solid && !spec.options.fill.opacity.has_value();
}

} // namespace

namespace {

// The bars refill: the layout is category-major, so the new rect list is the old one with every
// band-dependent field recomputed (the bands shrink when the count grows) and the new
// categories' rects appended after the old prefix (an append only extends the tail). The merged
// solid shapes are then rewritten in bar order into their existing segment buffers.
bool append_bars_into_scene(OptionsChartScene& scene, const ChartSpec& spec,
                            const ChartAppend& append, const ChartAppendEffect& effect,
                            std::size_t shapes_tail, std::size_t old_categories) {
    if (!bar_fill_is_plain(spec) || scene.shapes.size() < shapes_tail) {
        return false;
    }
    const std::size_t count = spec.series.size();
    // The post-append category count (the held scene still counts the pre-append categories):
    // the append extended the axis, so the new count is what the bands divide by now.
    std::size_t categories = spec.options.xaxis.categories.size();
    for (const ChartSeriesSpec& s : spec.series) {
        categories = std::max(categories, s.data.size());
    }
    if (categories == 0 || count == 0 || old_categories == 0 || categories < old_categories) {
        return false;
    }
    // A series has a merged shape exactly when it has at least one finite value; the held shapes
    // are compacted in series order over those series. The counts must agree with the tail.
    // has_rect as a bitmask over series slots (series counts are small; a vector<bool> would
    // allocate per append for this one predicate).
    std::vector<std::uint64_t> has_rect_words((count + 63) / 64, 0);
    const auto has_rect = [&](std::size_t s) noexcept {
        return (has_rect_words[s / 64] >> (s % 64)) & 1ULL;
    };
    for (std::size_t s = 0; s < count; ++s) {
        for (std::size_t c = 0; c < categories; ++c) {
            if (std::isfinite(sample_of(spec, s, c))) {
                has_rect_words[s / 64] |= 1ULL << (s % 64);
                break;
            }
        }
    }
    std::size_t expect_shapes = 0;
    for (const std::uint64_t w : has_rect_words) {
        expect_shapes += static_cast<std::size_t>(std::popcount(w));
    }
    if (expect_shapes == 0 || shapes_tail + expect_shapes != scene.shapes.size()) {
        return false;
    }
    // Verify the held rects are the prefix layout of the first old_categories categories: same
    // (series, category, value) sequence. Bands differ, the identity must not.
    {
        std::size_t at = 0;
        for (std::size_t c = 0; c < old_categories; ++c) {
            for (std::size_t s = 0; s < count; ++s) {
                if (!std::isfinite(sample_of(spec, s, c))) {
                    continue;
                }
                if (at >= scene.bars.size() || scene.bars[at].series != s ||
                    scene.bars[at].category != c || scene.bars[at].value != sample_of(spec, s, c)) {
                    return false;
                }
                ++at;
            }
        }
        if (at != scene.bars.size()) {
            return false;
        }
    }
    // Recompute the whole layout in place: the rect vector keeps its buffer (assign from a
    // reused scratch would copy; instead overwrite the prefix, then append the new categories).
    const ChartBarMode mode = bar_mode(spec);
    const double base = std::clamp(0.0, scene.value_min, scene.value_max);
    std::size_t write = 0;
    for (std::size_t c = 0; c < categories; ++c) {
        const ChartBand band = band_at(scene, spec, categories, c);
        double total = 0.0;
        if (mode == ChartBarMode::Stacked100) {
            for (std::size_t s = 0; s < count; ++s) {
                const double v = sample_of(spec, s, c);
                total += std::isfinite(v) ? std::abs(v) : 0.0;
            }
        }
        double pos_run = base;
        double neg_run = base;
        for (std::size_t s = 0; s < count; ++s) {
            double next_pos = pos_run;
            double next_neg = neg_run;
            ChartBarRect r;
            if (!bar_rect_at(spec, scene, mode, s, c, total, pos_run, neg_run, band.start,
                             band.size, next_pos, next_neg, r)) {
                continue;
            }
            pos_run = next_pos;
            neg_run = next_neg;
            if (c < old_categories) {
                scene.bars[write++] = r;
            } else {
                scene.bars.push_back(r);
            }
        }
    }
    // Rewrite the merged shapes in bar order.
    std::size_t shape_index = 0;
    for (std::size_t s = 0; s < count; ++s) {
        if (!has_rect(s)) {
            continue;
        }
        path::Path& path = scene.shapes[shapes_tail + shape_index].path;
        path.segments.clear();
        for (const ChartBarRect& bar : scene.bars) {
            if (bar.series != s || !(bar.rect.width > 0.0f) || !(bar.rect.height > 0.0f)) {
                continue;
            }
            // The same radii the builder used for this bar: the value end is rounded unless the
            // stacked rule leaves the segment square (make_bar_shapes' outermost pick). With
            // several series in a stack, recompute the outermost per (category, sign) from the
            // refilled rects; a grouped bar is always its own end.
            bool rounded = true;
            if (spec.options.bar.stacked &&
                spec.options.bar.border_radius_stacked == ChartBarRadiusStacked::Last) {
                rounded = false;
                const bool positive = bar.value >= 0.0;
                double best = -1.0;
                for (const ChartBarRect& other : scene.bars) {
                    if (other.category == bar.category && (other.value >= 0.0) == positive) {
                        best = std::max(best, std::fabs(other.to));
                    }
                }
                rounded = std::fabs(bar.to) >= best;
            }
            append_rounded_rect(path, bar.rect,
                                bar_corner_radii(bar.rect, scene.horizontal, bar.value >= 0.0,
                                                 spec.options.bar.border_radius,
                                                 spec.options.bar.border_radius_application,
                                                 rounded));
        }
        ++shape_index;
    }
    (void)append;
    (void)effect;
    return true;
}

// The scatter refill: the appended series' new marks splice in after its held marks (the builder
// emits marks series by series, so its range is contiguous), and its glyph segments append to
// its mark shape. The radius domain is the held one: append_keeps_extents kept the new points
// inside the held extents, so the z extent a bubble reads is unchanged... except scatter reads
// z as NaN, and a bubble append inside the held z extent keeps the extent by the same guard the
// caller applied (the caller checks the union; see append_keeps_extents).
bool append_scatter_into_scene(OptionsChartScene& scene, const ChartSpec& spec,
                               const ChartAppend& append, const ChartAppendEffect& effect,
                               std::size_t shapes_tail) {
    const std::size_t s = effect.series;
    const bool bubble = spec.type == ChartType::Bubble;
    if (s >= spec.series.size() || scene.mark_series.size() != scene.marks.size()) {
        return false;
    }
    // The new marks, laid out with the builder's inputs over the series' full point list.
    ChartScatterLayoutInput in;
    in.plot = scene.plot;
    in.x_min = scene.x_min;
    in.x_max = scene.x_max;
    in.y_min = scene.value_min;
    in.y_max = scene.value_max;
    in.min_radius = bubble ? 6.0f : 4.0f;
    in.max_radius = std::max(in.min_radius, std::min(scene.plot.width, scene.plot.height) / 6.0f);
    in.points = spec.series[s].points;
    if (!bubble) {
        // The builder reads a scatter point's z as NaN (minimum radius) regardless of what the
        // record carries; layout_scatter would otherwise size it from z. Zeroing a copy here
        // costs one allocation for this series only, on the refill path.
        std::vector<ChartScatterPoint> points = spec.series[s].points;
        for (ChartScatterPoint& pt : points) {
            pt.z = std::numeric_limits<double>::quiet_NaN();
        }
        in.points = points;
    }
    if (bubble) {
        // The builder's size domain is the z extent over finite-(x,y) points of EVERY series;
        // the refill must use the same union or radii shift. append_keeps_extents already
        // refuses a z outside the held union, so the union here is the held one.
        Extent zs;
        for (const ChartSeriesSpec& series : spec.series) {
            for (const ChartScatterPoint& p : series.points) {
                if (std::isfinite(p.x) && std::isfinite(p.y)) {
                    zs.add(p.z);
                }
            }
        }
        if (!zs.empty()) {
            in.size_min = zs.lo;
            in.size_max = zs.hi;
        }
    }
    std::vector<ChartScatterMark> fresh;
    for (const ChartScatterMark& m : layout_scatter(in)) {
        if (m.index >= effect.first) {
            fresh.push_back(m);
        }
    }
    // Find the series' held mark range [begin, end) and its shape index. The builder emits one
    // shape per series with at least one mark, in series order, and marks series by series.
    std::size_t begin = scene.marks.size();
    std::size_t end = begin;
    std::size_t shape_index = shapes_tail;
    {
        std::vector<std::uint64_t> per_series_words((spec.series.size() + 63) / 64, 0);
        const auto has_series = [&](std::size_t t) noexcept {
            return (per_series_words[t / 64] >> (t % 64)) & 1ULL;
        };
        for (std::size_t t : scene.mark_series) {
            if (t < spec.series.size()) {
                per_series_words[t / 64] |= 1ULL << (t % 64);
            }
        }
        (void)has_series;
        bool seen = false;
        for (std::size_t i = 0; i < scene.mark_series.size(); ++i) {
            if (scene.mark_series[i] == s) {
                if (!seen) {
                    begin = i;
                    seen = true;
                }
                end = i + 1;
            }
        }
        if (!seen) {
            return false; // the series had no marks: a rebuild owns the new shape slot
        }
        for (std::size_t t = 0; t < s; ++t) {
            shape_index += has_series(t) ? 1 : 0;
        }
        if (shape_index >= scene.shapes.size()) {
            return false;
        }
    }
    (void)begin;
    scene.marks.insert(scene.marks.begin() + static_cast<std::ptrdiff_t>(end), fresh.begin(),
                       fresh.end());
    scene.mark_series.insert(scene.mark_series.begin() + static_cast<std::ptrdiff_t>(end),
                             fresh.size(), s);
    path::Path& shape = scene.shapes[shape_index].path;
    for (const ChartScatterMark& m : fresh) {
        append_mark(shape, spec, m.center, m.radius);
    }
    (void)append;
    return true;
}

// The line/area points refill: the category count grew, so every point's x (and the tail's y)
// moves; the vectors are overwritten in place and the per-series mark shapes rebuilt from them
// (the curve is one shape per series, so the tail cannot be extended segment-wise), exactly as
// the builder emits them. Returns false when the held tail does not match the rebuild's shape
// count; the caller falls back to a full rebuild.
bool append_lines_into_scene(OptionsChartScene& scene, const ChartSpec& spec,
                             const OptionsChartPalette& pal, const ChartAppendEffect& effect,
                             std::size_t shapes_tail) {
    std::size_t categories = spec.options.xaxis.categories.size();
    for (const ChartSeriesSpec& s : spec.series) {
        categories = std::max(categories, s.data.size());
    }
    if (categories == 0 || scene.line_points.size() != spec.series.size() || pal.series.empty() ||
        shapes_tail > scene.shapes.size()) {
        return false;
    }
    const auto n = static_cast<float>(std::max<std::size_t>(categories, 1));
    for (std::size_t s = 0; s < spec.series.size(); ++s) {
        std::vector<path::PointF>& points = scene.line_points[s];
        points.resize(categories);
        for (std::size_t i = 0; i < categories; ++i) {
            const double v = sample_of(spec, s, i);
            const float x = scene.plot.x + (static_cast<float>(i) + 0.5f) / n * scene.plot.width;
            const float y = std::isfinite(v) ? pixel_of(v, scene.value_min, scene.value_max,
                                                        scene.plot.bottom(), scene.plot.y)
                                             : std::numeric_limits<float>::quiet_NaN();
            points[i] = {x, y};
        }
    }
    std::vector<path::PathShape> rebuilt;
    for (std::size_t s = 0; s < spec.series.size(); ++s) {
        append_line_series(rebuilt, spec, pal.series[s % pal.series.size()], scene.line_points[s],
                           scene.baseline, 1.0f, 1.0f);
    }
    if (shapes_tail + rebuilt.size() != scene.shapes.size()) {
        return false;
    }
    for (std::size_t i = 0; i < rebuilt.size(); ++i) {
        scene.shapes[shapes_tail + i] = std::move(rebuilt[i]);
    }
    (void)effect;
    return true;
}

} // namespace

bool append_into_scene(OptionsChartScene& scene, const ChartSpec& spec,
                       const OptionsChartPalette& pal, const ChartAppend& append,
                       const ChartAppendEffect& effect, std::size_t shapes_tail,
                       std::size_t old_categories) {
    if (spec.type == ChartType::Bar) {
        return append_bars_into_scene(scene, spec, append, effect, shapes_tail, old_categories);
    }
    if (spec.type == ChartType::Scatter || spec.type == ChartType::Bubble) {
        return append_scatter_into_scene(scene, spec, append, effect, shapes_tail);
    }
    if (spec.type == ChartType::Line || spec.type == ChartType::Area) {
        return append_lines_into_scene(scene, spec, pal, effect, shapes_tail);
    }
    return false;
}

} // namespace tessera::ui::chart::detail
