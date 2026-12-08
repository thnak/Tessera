// SPDX-License-Identifier: MIT
//
// Line chart raster (issue #184): a streaming polyline over a ChartSeriesRing, decimated to at most
// two points per pixel column and kept in a retained RGBA8 column ring so an appended sample
// re-rasterizes a narrow band, not the plot. Normative contract: docs/specs/chart-line-v1.md.
//
// The raster is W columns wide and covers the pixel columns [left, left + W) of an absolute column
// space (see ChartColumnMap). Column c lives in physical column c mod W, so scrolling never moves
// pixels: the newest columns overwrite the oldest ones and the owner draws the texture as two quads
// (make_chart_raster_quads) with the wrap point as the split. The y domain is pinned; changing it
// redraws everything.
//
// Bands are rasterized in chunks of at most 64 columns into a scratch image that carries a few
// columns of margin on each side, and only the inner columns are copied into the raster. The margin
// is what makes a band byte-identical to the same columns of a full draw: a rasterizer's
// antialiasing differs on the first and last column of its target, so those columns must never be
// ones the raster keeps.
//
// Steady-state allocation in this code: zero. The constructor allocates the pixels, the decimation
// buffer and the reusable path once. The rasterizer behind the seam may allocate; that is its own
// budget (docs/specs/chart-line-v1.md section 6).

#pragma once

#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/ui/chart/chart_raster.hpp"
#include "tessera/ui/chart/chart_tween.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace tessera::ui::chart {

// Style of one series after the first (issue #1117). The first series uses LineChartConfig::stroke
// and ::fill; every series shares the value domain, the time scale and the raster.
struct LineSeriesStyle {
    path::StrokeStyle stroke{path::Rgba8{250, 160, 90, 255}, 2.0f, path::LineCap::round,
                             path::LineJoin::round, 4.0f};
    std::optional<path::Rgba8> fill;
};

struct LineChartConfig {
    std::uint32_t width = 0;  // plot width in pixels = columns kept
    std::uint32_t height = 0; // plot height in pixels
    double origin_time = 0.0; // timestamp of absolute column 0
    double pixels_per_second = 60.0;
    float value_min = 0.0f; // pinned y domain, value_max must exceed value_min
    float value_max = 1.0f;
    path::StrokeStyle stroke{path::Rgba8{90, 190, 250, 255}, 2.0f, path::LineCap::round,
                             path::LineJoin::round, 4.0f};
    path::Rgba8 background{0, 0, 0, 0};
    // Area chart (issue #1110): when set, the region between the polyline and the bottom of the
    // plot is filled with this colour under the stroke. Band updates keep the same byte-identity
    // guarantee, because the fill's vertical edges sit at the first and last decimated point, which
    // are always outside a chunk's kept columns (they lie `reach` columns beyond its margin).
    std::optional<path::Rgba8> fill;
    // Multi-series (issue #1117): one entry per series after the first. All series share one
    // raster, one decimation buffer and the same column ring; each is stroked (and filled) in
    // series order, so a later series paints over an earlier one.
    std::vector<LineSeriesStyle> extra_series;
    // Initial draw (docs/design/chart-apexcharts-parity.md section 3): opt-in, off by default so
    // a chart that does not ask draws exactly as before. When enabled the first drawn picture is
    // revealed left to right over `speed_ms` (an area chart also fades in) by clipping the
    // retained texture, so no pixel is redrawn. Only that first draw animates: samples appended
    // later, scrolling and every streaming update show at once, never a tween per sample.
    ChartAnimationOptions animations{.enabled = false};
};

class LineChartRaster final {
public:
    struct Stats {
        std::uint64_t updates = 0;            // update() calls
        std::uint64_t band_rasters = 0;       // rasterizer calls (one per chunk)
        std::uint64_t full_rasters = 0;       // updates that redrew every column
        std::uint64_t truncation_rasters = 0; // full redraws because the ring dropped visible data
        std::uint64_t columns_rasterized = 0; // sum of band widths
        std::uint64_t points_emitted = 0;     // decimated vertices handed to the rasterizer
        std::uint64_t failures = 0;           // rasterizer errors
    };

    // Throws std::invalid_argument for a zero or oversized raster (see kMaxChartRaster*), a
    // non-finite or non-positive scale, an empty value domain or a non-positive stroke width.
    LineChartRaster(path::PathRasterizer& rasterizer, const LineChartConfig& config);

    // Brings the raster up to date with `ring`, redrawing only what the appended samples changed.
    // `ring` should hold at least the visible window's samples; a ring that dropped samples still
    // visible forces a full redraw (counted in Stats::truncation_rasters).
    [[nodiscard]] ChartRasterUpdate update(const ChartSeriesRing& ring);
    // Multi-series form: `rings[i]` is series i (config stroke first, then extra_series), so
    // rings.size() must equal series_count(). A ring that is empty draws nothing.
    [[nodiscard]] ChartRasterUpdate update(std::span<const ChartSeriesRing> rings);
    [[nodiscard]] std::size_t series_count() const noexcept {
        return styles_.size();
    }

    // The next update() redraws every column.
    void invalidate() noexcept {
        invalid_ = true;
    }
    // Pins a new y domain (max must exceed min) and invalidates; false when the domain is invalid.
    [[nodiscard]] bool set_value_range(float value_min, float value_max) noexcept;

    [[nodiscard]] std::span<const std::uint8_t> pixels() const noexcept {
        return {pixels_.data(), static_cast<std::size_t>(stride_bytes()) * config_.height};
    }
    [[nodiscard]] std::uint32_t width() const noexcept {
        return config_.width;
    }
    [[nodiscard]] std::uint32_t height() const noexcept {
        return config_.height;
    }
    [[nodiscard]] std::uint32_t stride_bytes() const noexcept {
        return config_.width * 4U;
    }
    // Absolute column shown at the left edge, and the physical column it sits in.
    [[nodiscard]] std::int64_t left_column() const noexcept {
        return left_;
    }
    [[nodiscard]] std::uint32_t wrap() const noexcept {
        return static_cast<std::uint32_t>(left_ % config_.width);
    }
    // The texture quads to draw: the whole ring, or while the initial draw runs only the revealed
    // left part of the data (the quads are cut, their uv ranges with them).
    [[nodiscard]] ChartRasterQuads quads() const noexcept;

    // Initial-draw animation (LineChartConfig::animations). The host calls advance(dt_ms) per
    // frame while animating(), then update(), which reports changed while the picture moves. A
    // chart with animation off, an idle tween and a non-positive dt do nothing.
    bool advance(double dt_ms);
    [[nodiscard]] bool animating() const noexcept {
        return tween_.is_active();
    }
    // The host's prefers-reduced-motion: the end state at once.
    void set_reduced_motion(bool reduced);
    // Draw opacity of the texture: an area chart fades in with the reveal, otherwise 1.
    [[nodiscard]] float opacity() const noexcept;
    [[nodiscard]] const ChartColumnMap& column_map() const noexcept {
        return map_;
    }
    [[nodiscard]] const Stats& stats() const noexcept {
        return stats_;
    }

    // Heap bytes this object owns for `config` (pixels, decimation buffer, path). Exact for the
    // sizes the constructor chooses, so the budget is a number a test can pin.
    [[nodiscard]] static std::uint64_t budget_bytes(const LineChartConfig& config);
    [[nodiscard]] std::uint64_t memory_bytes() const noexcept {
        return budget_bytes(config_);
    }

private:
    [[nodiscard]] ChartRasterUpdate draw(std::span<const ChartSeriesRing> rings);
    [[nodiscard]] std::int64_t data_columns() const noexcept;
    void clear_columns(std::uint32_t x, std::uint32_t count) noexcept;
    void fill_scratch() noexcept;
    void raster_columns(std::int64_t first, std::int64_t end, ChartRasterUpdate& update,
                        std::span<const ChartSeriesRing> rings);
    void raster_physical(std::span<const ChartSeriesRing> rings, std::int64_t abs_start,
                         std::uint32_t x, std::uint32_t count, ChartRasterUpdate& update);

    path::PathRasterizer* rasterizer_;
    LineChartConfig config_;
    ChartColumnMap map_;
    ChartYMap y_map_;
    std::int64_t reach_ = 0;
    std::vector<std::uint8_t> pixels_;
    std::vector<std::uint8_t> scratch_; // one chunk plus its edge margins, rasterized then copied
    std::vector<DecimatedPoint> points_;
    std::vector<LineSeriesStyle> styles_; // series 0 first
    std::vector<path::PathShape> shapes_; // per series: [2i] the area fill, [2i + 1] the line
    // What each series looked like at the last draw, to tell which ones changed.
    struct Rendered {
        bool present = false;
        std::int64_t newest_column = 0;
        double newest_ts = 0.0;
        double oldest_ts = 0.0;
    };
    std::vector<Rendered> rendered_series_;
    Stats stats_;
    std::int64_t left_ = 0;
    ChartTween tween_;
    bool animation_started_ = false;
    bool animation_dirty_ = false;
    bool host_reduced_motion_ = false;
    bool rendered_ = false;
    bool invalid_ = false;
};

} // namespace tessera::ui::chart
