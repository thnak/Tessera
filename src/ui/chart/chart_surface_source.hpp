// SPDX-License-Identifier: MIT
//
// The implementation seam of ChartSurface (Sparkline, Line, Pie or options raster behind one
// interface), split from chart_surface.cpp to keep that file under the size limit. Private: not
// installed, not public API.

#pragma once

#include "tessera/ui/chart/chart_map_raster.hpp"
#include "tessera/ui/chart/chart_overlay_model.hpp"
#include "tessera/ui/chart/chart_raster.hpp"
#include "tessera/ui/chart/chart_surface.hpp"
#include "tessera/ui/chart/options_chart.hpp"
#include "tessera/ui/chart/polar_chart.hpp"
#include "tessera/ui/chart/sankey_chart.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace tessera::ui::chart {

class ChartSurface::Source {
public:
    virtual ~Source() = default;
    [[nodiscard]] virtual ChartRasterUpdate update(std::span<const ChartSeriesRing> rings) = 0;
    virtual void invalidate() noexcept = 0;
    [[nodiscard]] virtual const std::uint8_t* pixels() const noexcept = 0;
    [[nodiscard]] virtual std::uint32_t width() const noexcept = 0;
    [[nodiscard]] virtual std::uint32_t height() const noexcept = 0;
    // Rebuilds the raster at a new size; false for a kind that keeps its size. May throw what the
    // raster constructor throws, leaving the old raster.
    virtual bool resize(std::uint32_t, std::uint32_t) {
        return false;
    }
    [[nodiscard]] virtual ChartRasterQuads quads() const noexcept = 0;
    // Source-specific accessibility value text; empty falls back to the per-series summary.
    [[nodiscard]] virtual std::string describe(std::span<const ChartSeriesRing>) const {
        return {};
    }
    virtual bool set_spec(const ChartSpec&, std::vector<ChartDiagnostic>*) {
        return false;
    }
    // Chart animation (options charts only; every other source is static).
    virtual bool advance(double) {
        return false;
    }
    [[nodiscard]] virtual bool animating() const noexcept {
        return false;
    }
    virtual void set_reduced_motion(bool) {}
    // Hover emphasis (pie, bar, scatter and bubble charts); a miss or an unsupported kind is false.
    virtual bool set_hover_point(path::PointF) {
        return false;
    }
    virtual bool clear_hover() {
        return false;
    }
    [[nodiscard]] virtual float opacity() const noexcept {
        return 1.0f;
    }
    [[nodiscard]] virtual const OptionsChartRaster* options_raster() const noexcept {
        return nullptr;
    }
    // The polar raster of a make_polar surface; null for every other kind.
    [[nodiscard]] virtual PolarChartRaster* polar_raster() noexcept {
        return nullptr;
    }
    // The map raster of a make_map surface; null for every other kind.
    [[nodiscard]] virtual MapChartRaster* map_raster() noexcept {
        return nullptr;
    }
    // The Sankey raster of a make_sankey surface; null for every other kind.
    [[nodiscard]] virtual SankeyChartRaster* sankey_raster() noexcept {
        return nullptr;
    }
    // The interaction overlay of an options chart (chart_overlay.hpp); true when it changed.
    virtual bool set_overlay(const ChartOverlayModel&) {
        return false;
    }
};

[[nodiscard]] std::unique_ptr<ChartSurface::Source>
make_sparkline_source(path::PathRasterizer& rasterizer, const SparklineConfig& config);
[[nodiscard]] std::unique_ptr<ChartSurface::Source>
make_line_source(path::PathRasterizer& rasterizer, const LineChartConfig& config);
[[nodiscard]] std::unique_ptr<ChartSurface::Source>
make_pie_source(path::PathRasterizer& rasterizer, const PieChartConfig& config);
[[nodiscard]] std::unique_ptr<ChartSurface::Source>
make_options_source(path::PathRasterizer& rasterizer, const OptionsChartConfig& config);

} // namespace tessera::ui::chart
