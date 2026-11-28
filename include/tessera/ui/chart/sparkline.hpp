// SPDX-License-Identifier: MIT
//
// Sparkline raster (issue #184): a tiny axis-less trend line over a whole ChartSeriesRing, with an
// auto-fit y domain and an optional dot on the newest sample. Normative contract:
// docs/specs/chart-line-v1.md.
//
// The x domain is [oldest, newest] stretched across the plot, so the series is decimated to two
// points per pixel column of that stretch. The y domain is auto-fit, which moves every vertex when
// an extreme changes, so a sparkline redraws fully when the ring changed and not at all otherwise.
// That is cheap by construction: the plot is small (a polyline of at most 2 * width points) and a
// frame with no new sample costs a comparison.

#pragma once

#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/ui/chart/chart_raster.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace tessera::ui::chart {

struct SparklineConfig {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    float padding = 2.0f; // pixels kept free on every side (stroke and dot stay inside)
    path::StrokeStyle stroke{path::Rgba8{90, 190, 250, 255}, 1.5f, path::LineCap::round,
                             path::LineJoin::round, 4.0f};
    bool end_dot = true;     // filled dot on the newest sample
    float dot_radius = 2.5f; // pixels
    path::Rgba8 background{0, 0, 0, 0};
};

class SparklineRaster final {
public:
    struct Stats {
        std::uint64_t updates = 0;
        std::uint64_t rasters = 0;
        std::uint64_t points_emitted = 0;
        std::uint64_t failures = 0;
    };

    // Throws std::invalid_argument for a zero or oversized raster, a negative or non-finite
    // padding, or a non-positive stroke width / dot radius.
    SparklineRaster(path::PathRasterizer& rasterizer, const SparklineConfig& config);

    // Redraws when the ring's oldest or newest sample changed since the last successful update.
    [[nodiscard]] ChartRasterUpdate update(const ChartSeriesRing& ring);

    void invalidate() noexcept {
        invalid_ = true;
    }

    [[nodiscard]] std::span<const std::uint8_t> pixels() const noexcept {
        return {pixels_.data(), pixels_.size()};
    }
    [[nodiscard]] std::uint32_t width() const noexcept {
        return config_.width;
    }
    [[nodiscard]] std::uint32_t height() const noexcept {
        return config_.height;
    }
    [[nodiscard]] const Stats& stats() const noexcept {
        return stats_;
    }
    [[nodiscard]] static std::uint64_t budget_bytes(const SparklineConfig& config);
    [[nodiscard]] std::uint64_t memory_bytes() const noexcept {
        return budget_bytes(config_);
    }

private:
    void clear() noexcept;

    path::PathRasterizer* rasterizer_;
    SparklineConfig config_;
    std::vector<std::uint8_t> pixels_;
    std::vector<DecimatedPoint> points_;
    std::array<path::PathShape, 2> shapes_; // [0] the line, [1] the end dot
    Stats stats_;
    double rendered_newest_ts_ = 0.0;
    double rendered_oldest_ts_ = 0.0;
    std::size_t rendered_size_ = 0;
    bool rendered_ = false;
    bool invalid_ = false;
};

} // namespace tessera::ui::chart
