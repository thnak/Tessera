// SPDX-License-Identifier: MIT
//
// Pie and Donut raster (issue #1076): the slices of chart_pie.hpp filled into a retained RGBA8
// image through the path seam. Unlike the Line raster there is no column ring: a pie is a function
// of its values alone, so update() redraws the whole image when a value changed and does nothing
// otherwise. Normative contract: docs/specs/chart-line-v1.md section 9 ("Pie and Donut").
//
// Steady-state allocation in this code: zero. The constructor allocates the pixels and one path per
// slice. The rasterizer behind the seam may allocate (docs/specs/chart-line-v1.md section 6).

#pragma once

#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/ui/chart/chart_pie.hpp"
#include "tessera/ui/chart/chart_raster.hpp"
#include "tessera/ui/chart/chart_tween.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace tessera::ui::chart {

struct PieChartConfig {
    std::uint32_t width =
        0; // raster size in pixels; the circle is centred and fits the smaller side
    std::uint32_t height = 0;
    float inner_ratio = 0.0f; // hole radius as a share of the outer radius; 0 is a pie, 0.6 a donut
    float gap = 0.0f;         // radians trimmed from each side of a slice
    float start_angle = -1.57079632679489661923f; // 12 o'clock
    bool clockwise = true;
    path::Rgba8 background{0, 0, 0, 0};
    // One entry per slice: its fill colour (the slice count is colors.size()) and its name for the
    // accessibility text (an empty or missing name reads "slice N").
    std::vector<path::Rgba8> colors;
    std::vector<std::string> labels;
    // Sweep-in on the first draw and a tween between value sets (docs/design/
    // chart-apexcharts-parity.md section 3): opt-in, so a pie that does not ask redraws at once
    // as before. Hover emphasis (set_hover_point) works with animation off too, then instantly.
    ChartAnimationOptions animations{.enabled = false};
};

class PieChartRaster final {
public:
    // Throws std::invalid_argument for a zero or oversized raster (kMaxChartRaster*), no slices,
    // or a non-finite ratio, gap or angle. The circle is inset one pixel from the smaller side.
    PieChartRaster(path::PathRasterizer& rasterizer, const PieChartConfig& config);

    // Redraws the image when `values` (one per slice; a missing value counts as 0) differ from
    // the last drawn ones or after invalidate(); otherwise reports no change. The result is always
    // a full-image update (one band of full width).
    [[nodiscard]] ChartRasterUpdate update(std::span<const float> values);
    void invalidate() noexcept {
        invalid_ = true;
    }

    // Animation: the first update() starts the sweep, a later change of values tweens the slice
    // angles. The host calls advance(dt_ms) per frame while animating(), then update(). While a
    // tween runs (or a hover is held) the image is drawn from the tweened angles; otherwise from
    // the final slices, so the last frame equals a never-animated pie bit for bit. A static pie,
    // an idle tween and a non-positive dt do nothing.
    bool advance(double dt_ms);
    [[nodiscard]] bool animating() const noexcept {
        return tween_.is_active();
    }
    void set_reduced_motion(bool reduced);
    // Hover emphasis: the slice under `point` (raster pixels) gains emphasis and the others dim;
    // a miss clears the hover. True when the hovered slice changed (the next update() redraws).
    // Needs one update() first (no slices before it).
    bool set_hover_point(path::PointF point);
    bool clear_hover();
    [[nodiscard]] std::optional<std::size_t> hovered_slice() const noexcept {
        return hover_;
    }
    [[nodiscard]] const ChartTween& tween() const noexcept {
        return tween_;
    }

    // The slice under `point` (raster pixels) of the last drawn values, or nothing.
    [[nodiscard]] std::optional<std::size_t> slice_at(path::PointF point) const noexcept;
    [[nodiscard]] std::span<const PieSlice> slices() const noexcept {
        return slices_;
    }

    [[nodiscard]] std::span<const std::uint8_t> pixels() const noexcept {
        return pixels_;
    }
    [[nodiscard]] std::uint32_t width() const noexcept {
        return config_.width;
    }
    [[nodiscard]] std::uint32_t height() const noexcept {
        return config_.height;
    }
    [[nodiscard]] const PieChartConfig& config() const noexcept {
        return config_;
    }
    [[nodiscard]] const PieGeometry& geometry() const noexcept {
        return geometry_;
    }

private:
    void sync_tween();

    path::PathRasterizer* rasterizer_;
    PieChartConfig config_;
    PieGeometry geometry_;
    std::vector<std::uint8_t> pixels_;
    std::vector<PieSlice> slices_;
    std::vector<float> drawn_;
    std::vector<path::PathShape> shapes_;
    std::vector<ChartTweenRecord> records_;
    ChartTween tween_;
    std::optional<std::size_t> hover_;
    bool tween_ready_ = false;
    bool host_reduced_motion_ = false;
    bool rendered_ = false;
    bool invalid_ = false;
};

} // namespace tessera::ui::chart
