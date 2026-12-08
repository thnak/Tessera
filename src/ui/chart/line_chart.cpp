// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_series.hpp"
#include "tessera/ui/chart/line_chart.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace tessera::ui::chart {
namespace {

// Pixels around a vertex that its stroke can reach: half the width, widened by the miter limit for
// miter joins, plus a pixel of antialiasing and a pixel of slack.
[[nodiscard]] std::int64_t stroke_reach(const path::StrokeStyle& stroke) noexcept {
    const float widen =
        stroke.join == path::LineJoin::miter ? std::max(stroke.miter_limit, 1.0f) : 1.0f;
    return static_cast<std::int64_t>(std::ceil(0.5f * stroke.width * widen)) + 2;
}

// A band is rasterized in chunks of this many columns, each with kEdgeMargin extra columns of
// scratch on both sides that are rasterized but never copied (see line_chart.hpp).
constexpr std::uint32_t kChunkColumns = 64;
constexpr std::uint32_t kEdgeMargin = 4;
constexpr std::uint32_t kScratchColumns = kChunkColumns + 2 * kEdgeMargin;

[[nodiscard]] std::int64_t max_reach(const LineChartConfig& c) noexcept {
    std::int64_t reach = stroke_reach(c.stroke);
    for (const LineSeriesStyle& s : c.extra_series) {
        reach = std::max(reach, stroke_reach(s.stroke));
    }
    return reach;
}

[[nodiscard]] float max_stroke_width(const LineChartConfig& c) noexcept {
    float width = c.stroke.width;
    for (const LineSeriesStyle& s : c.extra_series) {
        width = std::max(width, s.stroke.width);
    }
    return width;
}

[[nodiscard]] std::size_t point_capacity(const LineChartConfig& config) noexcept {
    return decimated_capacity(static_cast<std::size_t>(kScratchColumns) +
                              2 * static_cast<std::size_t>(max_reach(config)) + 2);
}

void validate(const LineChartConfig& c) {
    if (c.width == 0 || c.height == 0 || c.width > kMaxChartRasterWidth ||
        c.height > kMaxChartRasterHeight ||
        static_cast<std::uint64_t>(c.width) * c.height * 4ULL > kMaxChartRasterBytes) {
        throw std::invalid_argument("line chart raster size is zero or over the budget");
    }
    if (!std::isfinite(c.pixels_per_second) || !(c.pixels_per_second > 0.0) ||
        !std::isfinite(c.origin_time)) {
        throw std::invalid_argument("line chart needs a finite origin and a positive scale");
    }
    if (!std::isfinite(c.value_min) || !std::isfinite(c.value_max) ||
        !(c.value_max > c.value_min)) {
        throw std::invalid_argument("line chart needs a finite, non-empty value domain");
    }
    if (!std::isfinite(c.stroke.width) || !(c.stroke.width > 0.0f)) {
        throw std::invalid_argument("line chart needs a positive stroke width");
    }
    for (const LineSeriesStyle& s : c.extra_series) {
        if (!std::isfinite(s.stroke.width) || !(s.stroke.width > 0.0f)) {
            throw std::invalid_argument("line chart needs a positive stroke width");
        }
    }
}

[[nodiscard]] ChartYMap make_y_map(const LineChartConfig& c) noexcept {
    const float inset = std::ceil(0.5f * max_stroke_width(c));
    return ChartYMap{c.value_min, c.value_max, inset, static_cast<float>(c.height) - inset};
}

} // namespace

std::uint64_t LineChartRaster::budget_bytes(const LineChartConfig& config) {
    const std::uint64_t pixels = static_cast<std::uint64_t>(config.width) * 4ULL * config.height;
    const std::uint64_t scratch =
        static_cast<std::uint64_t>(kScratchColumns) * 4ULL * config.height;
    const std::uint64_t points = point_capacity(config);
    std::uint64_t segments = points + 2 + (config.fill.has_value() ? points + 3 : 0);
    for (const LineSeriesStyle& s : config.extra_series) {
        segments += points + 2 + (s.fill.has_value() ? points + 3 : 0);
    }
    // Per-series bookkeeping: the style copy, the fill and line shapes, the change-tracking record
    // (a flag, a column and two timestamps), and the config copy's extra_series.
    const std::uint64_t series = 1 + config.extra_series.size();
    const std::uint64_t tracking = sizeof(std::int64_t) * 2 + sizeof(double) * 2;
    const std::uint64_t bookkeeping =
        series * (sizeof(LineSeriesStyle) + 2 * sizeof(path::PathShape) + tracking) +
        config.extra_series.size() * sizeof(LineSeriesStyle);
    return pixels + scratch + points * sizeof(DecimatedPoint) +
           segments * sizeof(path::PathSegment) + bookkeeping;
}

LineChartRaster::LineChartRaster(path::PathRasterizer& rasterizer, const LineChartConfig& config)
    : rasterizer_(&rasterizer),
      config_(config),
      map_{config.origin_time, config.pixels_per_second},
      y_map_(make_y_map(config)),
      reach_(max_reach(config)),
      tween_(config.animations) {
    validate(config);
    styles_.reserve(1 + config_.extra_series.size());
    styles_.push_back(LineSeriesStyle{config_.stroke, config_.fill});
    styles_.insert(styles_.end(), config_.extra_series.begin(), config_.extra_series.end());
    shapes_.resize(2 * styles_.size());
    rendered_series_.resize(styles_.size());
    pixels_.resize(static_cast<std::size_t>(stride_bytes()) * config_.height);
    scratch_.resize(static_cast<std::size_t>(kScratchColumns) * 4U * config_.height);
    clear_columns(0, config_.width);
    points_.resize(point_capacity(config_));
    for (std::size_t i = 0; i < styles_.size(); ++i) {
        shapes_[2 * i + 1].path.segments.reserve(points_.size() + 2);
        shapes_[2 * i + 1].paint.stroke = styles_[i].stroke;
        if (styles_[i].fill.has_value()) {
            shapes_[2 * i].path.segments.reserve(points_.size() + 3);
            shapes_[2 * i].paint.fill = styles_[i].fill;
        }
    }
}

bool LineChartRaster::set_value_range(float value_min, float value_max) noexcept {
    if (!std::isfinite(value_min) || !std::isfinite(value_max) || !(value_max > value_min)) {
        return false;
    }
    config_.value_min = value_min;
    config_.value_max = value_max;
    y_map_ = make_y_map(config_);
    invalid_ = true;
    return true;
}

void LineChartRaster::clear_columns(std::uint32_t x, std::uint32_t count) noexcept {
    const path::Rgba8 bg = config_.background;
    for (std::uint32_t row = 0; row < config_.height; ++row) {
        std::uint8_t* out = pixels_.data() + static_cast<std::size_t>(row) * stride_bytes() +
                            static_cast<std::size_t>(x) * 4U;
        for (std::uint32_t i = 0; i < count; ++i) {
            out[0] = bg.r;
            out[1] = bg.g;
            out[2] = bg.b;
            out[3] = bg.a;
            out += 4;
        }
    }
}

void LineChartRaster::fill_scratch() noexcept {
    const path::Rgba8 bg = config_.background;
    for (std::size_t i = 0; i + 3 < scratch_.size(); i += 4) {
        scratch_[i] = bg.r;
        scratch_[i + 1] = bg.g;
        scratch_[i + 2] = bg.b;
        scratch_[i + 3] = bg.a;
    }
}

void LineChartRaster::raster_physical(std::span<const ChartSeriesRing> rings,
                                      std::int64_t abs_start, std::uint32_t x, std::uint32_t count,
                                      ChartRasterUpdate& update) {
    constexpr std::uint32_t kScratchStride = kScratchColumns * 4U;
    for (std::uint32_t done = 0; done < count; done += kChunkColumns) {
        const std::uint32_t chunk = std::min(kChunkColumns, count - done);
        const std::int64_t first = abs_start + done;
        const std::int64_t scratch_first = first - kEdgeMargin;
        const std::uint32_t scratch_width = chunk + 2 * kEdgeMargin;
        fill_scratch();
        const path::RasterTarget target{std::span<std::uint8_t>(scratch_.data(), scratch_.size()),
                                        scratch_width, config_.height, kScratchStride};
        // One rasterize call per series, composited over the scratch in series order. A call takes
        // a contiguous shape list, and copying shapes into a gathered list would allocate.
        for (std::size_t i = 0; i < rings.size(); ++i) {
            const ChartSeriesRing& ring = rings[i];
            const SampleRange range = sample_range_for_columns(
                ring, map_, scratch_first - reach_, scratch_first + scratch_width - 1 + reach_);
            const std::size_t emitted = decimate_min_max(ring, map_, range, points_);
            stats_.points_emitted += emitted;
            if (emitted == 0) {
                continue;
            }
            const std::span<const DecimatedPoint> pts(points_.data(), emitted);
            build_polyline(pts, static_cast<double>(scratch_first), y_map_,
                           shapes_[2 * i + 1].path);
            const bool filled = styles_[i].fill.has_value();
            if (filled) {
                build_area_polygon(pts, static_cast<double>(scratch_first), y_map_,
                                   static_cast<float>(config_.height), shapes_[2 * i].path);
            }
            ++stats_.band_rasters;
            if (!rasterizer_
                     ->rasterize(std::span<const path::PathShape>(
                                     shapes_.data() + 2 * i + (filled ? 0 : 1), filled ? 2 : 1),
                                 target)
                     .has_value()) {
                ++stats_.failures;
                update.failed = true;
                invalid_ = true;
            }
        }
        for (std::uint32_t row = 0; row < config_.height; ++row) {
            std::copy_n(scratch_.data() + static_cast<std::size_t>(row) * kScratchStride +
                            static_cast<std::size_t>(kEdgeMargin) * 4U,
                        static_cast<std::size_t>(chunk) * 4U,
                        pixels_.data() + static_cast<std::size_t>(row) * stride_bytes() +
                            static_cast<std::size_t>(x + done) * 4U);
        }
    }
    stats_.columns_rasterized += count;
    if (!update.full && update.band_count < 2) {
        update.bands[update.band_count++] = ChartColumnBand{x, count};
    }
}

void LineChartRaster::raster_columns(std::int64_t first, std::int64_t end,
                                     ChartRasterUpdate& update,
                                     std::span<const ChartSeriesRing> rings) {
    if (end <= first) {
        return;
    }
    const auto width = static_cast<std::int64_t>(config_.width);
    const auto x = static_cast<std::uint32_t>(first % width);
    const auto total = static_cast<std::uint32_t>(end - first);
    const std::uint32_t head = std::min(total, config_.width - x);
    raster_physical(rings, first, x, head, update);
    if (head < total) {
        raster_physical(rings, first + head, 0, total - head, update);
    }
}

ChartRasterUpdate LineChartRaster::update(const ChartSeriesRing& ring) {
    return update(std::span<const ChartSeriesRing>(&ring, 1));
}

ChartRasterUpdate LineChartRaster::update(std::span<const ChartSeriesRing> rings) {
    ChartRasterUpdate result = draw(rings);
    // The initial draw starts with the first picture, once. Later samples never restart it.
    if (!animation_started_ && rendered_) {
        animation_started_ = true;
        tween_.start({}, ChartInitialDraw::LineDraw);
        animation_dirty_ = animation_dirty_ || tween_.is_active();
    }
    if (animation_dirty_) {
        animation_dirty_ = false;
        result.changed = true; // the picture changed (clip, opacity) though no texel did
    }
    return result;
}

bool LineChartRaster::advance(double dt_ms) {
    if (!tween_.advance(dt_ms)) {
        return false;
    }
    animation_dirty_ = true;
    return true;
}

void LineChartRaster::set_reduced_motion(bool reduced) {
    host_reduced_motion_ = reduced;
    ChartAnimationOptions options = config_.animations;
    options.reduced_motion = options.reduced_motion || reduced;
    const bool was_active = tween_.is_active();
    tween_.set_options(std::move(options));
    animation_dirty_ = animation_dirty_ || (was_active && !tween_.is_active());
}

float LineChartRaster::opacity() const noexcept {
    return styles_.empty() || !config_.fill.has_value() ? 1.0f : tween_.line_progress();
}

std::int64_t LineChartRaster::data_columns() const noexcept {
    std::int64_t last = left_;
    for (const Rendered& r : rendered_series_) {
        if (r.present) {
            last = std::max(last, r.newest_column);
        }
    }
    return std::clamp<std::int64_t>(last - left_ + 1, 1, config_.width);
}

ChartRasterQuads LineChartRaster::quads() const noexcept {
    const ChartRasterQuads all = make_chart_raster_quads(config_.width, wrap());
    const float progress = tween_.line_progress();
    if (progress >= 1.0f) {
        return all;
    }
    // Reveal over the columns that hold data, so a half-filled window is not "drawn" at half time.
    const float limit = progress * static_cast<float>(data_columns());
    ChartRasterQuads cut;
    for (std::uint32_t i = 0; i < all.count; ++i) {
        ChartRasterQuad q = all.quads[i];
        if (q.dst_x >= limit) {
            break;
        }
        if (q.dst_x + q.dst_width > limit) {
            const float keep = (limit - q.dst_x) / q.dst_width;
            q.u1 = q.u0 + (q.u1 - q.u0) * keep;
            q.dst_width = limit - q.dst_x;
        }
        cut.quads[cut.count++] = q;
    }
    return cut;
}

ChartRasterUpdate LineChartRaster::draw(std::span<const ChartSeriesRing> rings) {
    ++stats_.updates;
    ChartRasterUpdate result;
    if (rings.size() != styles_.size()) {
        throw std::invalid_argument("line chart update needs one ring per series");
    }
    bool any = false;
    bool have_time = false;
    double newest = 0.0;
    for (const ChartSeriesRing& ring : rings) {
        if (ring.empty()) {
            continue;
        }
        any = true;
        newest = have_time ? std::max(newest, ring.newest().timestamp) : ring.newest().timestamp;
        have_time = true;
    }
    if (!any) {
        for (Rendered& r : rendered_series_) {
            r.present = false;
        }
        if (rendered_) {
            clear_columns(0, config_.width);
            left_ = 0;
            rendered_ = false;
            result.changed = result.full = true;
            result.band_count = 1;
            result.bands[0] = ChartColumnBand{0, config_.width};
        }
        return result;
    }
    const std::int64_t newest_column = map_.column(newest);
    const auto width = static_cast<std::int64_t>(config_.width);
    const std::int64_t new_left = std::max<std::int64_t>(0, newest_column - width + 1);

    bool full = !rendered_ || invalid_;
    bool changed = full;
    bool truncated = false;
    std::int64_t from = newest_column + 1; // first column an incremental draw must rewrite
    for (std::size_t i = 0; i < rings.size(); ++i) {
        const ChartSeriesRing& ring = rings[i];
        const Rendered& r = rendered_series_[i];
        if (ring.empty() != !r.present) {
            changed = full = true; // a series appeared or emptied
            continue;
        }
        if (ring.empty()) {
            continue;
        }
        const double s_newest = ring.newest().timestamp;
        const double s_oldest = ring.oldest().timestamp;
        if (s_newest == r.newest_ts && s_oldest == r.oldest_ts) {
            continue;
        }
        changed = true;
        if (s_newest < r.newest_ts || s_oldest > r.newest_ts || new_left - left_ >= width ||
            r.newest_column + 1 < new_left) {
            full = true;
        } else if (s_oldest != r.oldest_ts && map_.column(s_oldest) > new_left) {
            full = true;
            truncated = true;
        }
        from = std::min(from, r.newest_column);
    }
    if (!changed) {
        return result;
    }
    if (truncated && !(!rendered_ || invalid_)) {
        ++stats_.truncation_rasters;
    }

    result.changed = true;
    if (full) {
        ++stats_.full_rasters;
        result.full = true;
        clear_columns(0, config_.width);
        left_ = new_left;
        raster_columns(left_, newest_column + 1, result, rings);
        result.band_count = 1;
        result.bands[0] = ChartColumnBand{0, config_.width};
    } else {
        left_ = new_left;
        raster_columns(std::max(left_, from - reach_), newest_column + 1, result, rings);
    }
    rendered_ = !result.failed;
    if (!result.failed) {
        invalid_ = false; // a completed redraw satisfies invalidate(); only a failure keeps it set
    }
    for (std::size_t i = 0; i < rings.size(); ++i) {
        Rendered& r = rendered_series_[i];
        r.present = !rings[i].empty();
        if (r.present) {
            r.newest_ts = rings[i].newest().timestamp;
            r.oldest_ts = rings[i].oldest().timestamp;
            r.newest_column = map_.column(r.newest_ts);
        }
    }
    return result;
}

} // namespace tessera::ui::chart
