// SPDX-License-Identifier: MIT
//
// Options-object chart raster (docs/design/chart-options-api.md): bars (grouped, stacked, 100%
// stacked, horizontal, negatives) and scatter / bubble drawn from a ChartSpec into a retained
// RGBA8 image through the path seam. Like the pie raster there is no column ring: the image is a
// function of the spec, so update() redraws it when the spec changed and does nothing otherwise.
//
// The pure half is build_options_chart_scene: spec and size in, plot geometry and path shapes out,
// with no rasterizer. It composes chart_scale.hpp (nice axes), chart_bar_layout.hpp and
// chart_scatter_layout.hpp, so the drawn marks and the probe/tooltip units agree by construction.
//
// Text (tick labels, data labels, a legend) is not drawn here: the path seam has no text. The
// axes show gridlines and ruled baselines; the values are in describe_options_chart() for the
// accessibility tree. Animation is not built yet (docs/design/chart-apexcharts-parity.md, 3).

#pragma once

#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/rendering/rhi/types.hpp"
#include "tessera/ui/chart/chart_bar_layout.hpp"
#include "tessera/ui/chart/chart_options.hpp"
#include "tessera/ui/chart/chart_raster.hpp"
#include "tessera/ui/chart/chart_scatter_layout.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace tessera::ui::chart {

// Empty space kept around the plot, in pixels.
inline constexpr float kOptionsChartInset = 8.0f;

struct OptionsChartPalette {
    std::vector<path::Rgba8> series;
    path::Rgba8 grid;
    path::Rgba8 axis;
};

// The palette a spec draws with: options.colors when set, otherwise the theme mode's defaults.
[[nodiscard]] OptionsChartPalette options_chart_palette(const ChartOptions& options);

struct OptionsChartScene {
    std::vector<path::PathShape> shapes;  // draw order: grid, axis lines, marks
    rendering::rhi::Rect plot;            // raster pixels
    std::vector<ChartBarRect> bars;       // bar charts; rect in raster pixels
    std::vector<ChartScatterMark> marks;  // scatter and bubble; centre in raster pixels
    std::vector<std::size_t> mark_series; // the series of marks[i]
    double value_min = 0.0;               // the value axis (bar) or y axis (scatter, bubble)
    double value_max = 1.0;
    double x_min = 0.0; // the x axis of a scatter or bubble chart
    double x_max = 1.0;
    std::vector<double> value_ticks; // gridline values inside the domain
    std::vector<double> x_ticks;
};

// Geometry for a bar, scatter or bubble spec; an empty scene (no shapes) for any other type, a
// spec with errors, or a raster too small to hold the inset plot.
[[nodiscard]] OptionsChartScene
build_options_chart_scene(const ChartSpec& spec, std::uint32_t width, std::uint32_t height);

// Role-neutral text alternative: the chart kind, then every series with its per-point values
// ("Sales: Q1 10, Q2 -5"). At most 200 points are listed, then "and N more".
[[nodiscard]] std::string describe_options_chart(const ChartSpec& spec);

struct OptionsChartConfig {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    ChartSpec spec;
    path::Rgba8 background{0, 0, 0, 0};
};

class OptionsChartRaster final {
public:
    // Throws std::invalid_argument for a zero or oversized raster (kMaxChartRaster*), a type this
    // raster does not draw (line, area, pie, donut have their own factories) or a spec with an
    // Error diagnostic; what() names the first diagnostic code and path.
    OptionsChartRaster(path::PathRasterizer& rasterizer, const OptionsChartConfig& config);

    // Replaces the spec (same size). False, with the old spec kept, when the new one has an Error
    // diagnostic or an unsupported type; `diagnostics` receives the full list either way.
    [[nodiscard]] bool set_spec(const ChartSpec& spec,
                                std::vector<ChartDiagnostic>* diagnostics = nullptr);

    [[nodiscard]] ChartRasterUpdate update();
    void invalidate() noexcept {
        invalid_ = true;
    }

    [[nodiscard]] const ChartSpec& spec() const noexcept {
        return config_.spec;
    }
    [[nodiscard]] const OptionsChartScene& scene() const noexcept {
        return scene_;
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

private:
    path::PathRasterizer* rasterizer_;
    OptionsChartConfig config_;
    OptionsChartScene scene_;
    std::vector<std::uint8_t> pixels_;
    bool rendered_ = false;
    bool invalid_ = true;
};

} // namespace tessera::ui::chart
