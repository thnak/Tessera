// SPDX-License-Identifier: MIT
//
// Chart surface (issue #1082): the unit a Sparkline / Line component paints. It owns the RGBA8 RHI
// texture, a Sparkline or Line raster over it, and the ChartSeriesRing the developer's C++ appends
// to (the ADR-040 `bind::` handle). update() rasterizes what the appended samples changed and
// uploads only the rewritten column bands with Texture::write_region. Normative contract:
// docs/specs/chart-line-v1.md section 9.
//
// Like ChartNode it is not a scene node (chart-node-v1.md section 1): the owner places it, draws
// quads() with push_texture, and attaches accessibility() to the node it paints inside.

#pragma once

#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/ui/chart/chart_map_raster.hpp"
#include "tessera/ui/chart/chart_raster.hpp"
#include "tessera/ui/chart/chart_series.hpp"
#include "tessera/ui/chart/line_chart.hpp"
#include "tessera/ui/chart/options_chart.hpp"
#include "tessera/ui/chart/pie_chart.hpp"
#include "tessera/ui/chart/polar_chart.hpp"
#include "tessera/ui/chart/sankey_chart.hpp"
#include "tessera/ui/chart/sparkline.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace tessera::ui::chart {

class ChartInteraction;

// What an assistive technology reads: a chart is an image with a name and a text alternative.
struct ChartSurfaceAccessibility {
    std::string role = "img";
    std::string label; // set by the owner (the component's `aria-label`)
    std::string value; // generated from the series: latest value, range and sample count
    // Live-region text: the label of the keyboard-focused data point (chart_keynav.hpp), empty
    // without focus. The binding maps it to aria-live and aria-valuetext.
    std::string live;
    // The data table fallback (chart_export.hpp, chart_data_table_text) of an options chart:
    // caption, column names and rows, tab separated, empty for other surfaces. A binding exposes
    // it as the table a screen reader can read in place of the picture.
    std::string data_table;
};

struct ChartSurfaceUpdate {
    bool changed = false;
    bool failed = false;     // the rasterizer refused or an upload threw; the next update() retries
    bool full = false;       // every column was uploaded
    std::uint32_t bands = 0; // write_region calls made
    std::uint64_t bytes = 0; // texel bytes uploaded
};

class ChartSurface final {
public:
    struct Stats {
        std::uint64_t updates = 0;
        std::uint64_t uploads = 0;        // write_region calls
        std::uint64_t bytes_uploaded = 0; // texel bytes
        std::uint64_t full_uploads = 0;
        std::uint64_t texture_creations = 0; // first creation plus every device-loss recreation
    };

    // Throws std::invalid_argument for what the raster constructors refuse and for a zero
    // `series_capacity`. The surface keeps pointers to `device` and `rasterizer`: both must
    // outlive it (or be replaced through recreate_texture / the owner's teardown).
    [[nodiscard]] static std::unique_ptr<ChartSurface>
    make_sparkline(rendering::rhi::Device& device, path::PathRasterizer& rasterizer,
                   const SparklineConfig& config, std::size_t series_capacity,
                   std::string label = {});
    [[nodiscard]] static std::unique_ptr<ChartSurface>
    make_line(rendering::rhi::Device& device, path::PathRasterizer& rasterizer,
              const LineChartConfig& config, std::size_t series_capacity, std::string label = {});
    // A line chart with the region under the polyline filled (issue #1110): the same column ring,
    // cache and band uploads. `config.fill` defaults to the stroke colour at 25% alpha when unset.
    [[nodiscard]] static std::unique_ptr<ChartSurface>
    make_area(rendering::rhi::Device& device, path::PathRasterizer& rasterizer,
              LineChartConfig config, std::size_t series_capacity, std::string label = {});

    // A pie (or, with `inner_ratio` > 0, donut) of `config.colors.size()` slices (issue #1076). A
    // slice is a series: its value is the newest sample of `series(i)`, set with set_value(), and
    // the image redraws only when a value changed. The surface has no time axis.
    [[nodiscard]] static std::unique_ptr<ChartSurface> make_pie(rendering::rhi::Device& device,
                                                                path::PathRasterizer& rasterizer,
                                                                const PieChartConfig& config,
                                                                std::string label = {});

    // A bar, scatter or bubble chart drawn from an options record
    // (docs/design/chart-options-api.md). The data lives in the spec, not in a series ring: use
    // set_spec() to change it. Throws std::invalid_argument for what OptionsChartRaster refuses (a
    // spec with an Error diagnostic, a type drawn by another factory) and std::runtime_error when
    // the device refuses the texture.
    [[nodiscard]] static std::unique_ptr<ChartSurface>
    make_options(rendering::rhi::Device& device, path::PathRasterizer& rasterizer,
                 const OptionsChartConfig& config, std::string label = {});
    // A radialBar, gauge, polarArea, radar, funnel or pyramid chart drawn from a ChartSpec
    // (polar_chart.hpp, docs/design/chart-polar.md): grow-in, update tween, hover emphasis and
    // tooltip, set_spec(), accessibility text. The raster is reachable through polar() for the
    // keyboard, the legend toggle and the data table. Throws what PolarChartRaster refuses and
    // std::runtime_error when the device refuses the texture.
    [[nodiscard]] static std::unique_ptr<ChartSurface> make_polar(rendering::rhi::Device& device,
                                                                  path::PathRasterizer& rasterizer,
                                                                  const PolarChartConfig& config,
                                                                  std::string label = {});
    [[nodiscard]] PolarChartRaster* polar() noexcept;

    // A choropleth, bubble or arc map (chart_map_raster.hpp, docs/design/chart-map-family.md):
    // reveal, update and drilldown animation, hover, tooltip, legend, zoom and pan, states and
    // accessibility text. The raster is reachable through map() for set_spec(), the camera, the
    // keyboard and drilldown. Throws what MapChartRaster refuses and std::runtime_error when the
    // device refuses the texture.
    [[nodiscard]] static std::unique_ptr<ChartSurface> make_map(rendering::rhi::Device& device,
                                                                path::PathRasterizer& rasterizer,
                                                                const MapConfig& config,
                                                                std::string label = {});
    [[nodiscard]] MapChartRaster* map() noexcept;

    // A Sankey diagram (sankey_chart.hpp, docs/design/chart-companion-types.md section 5): node
    // labels, hover dimming and readout, update tween by node id, reduced motion and accessibility
    // text (the links as the value text and the data table). The raster is reachable through
    // sankey() for set_spec(). Throws what SankeyChartRaster refuses (a zero or oversized raster)
    // and std::runtime_error when the device refuses the texture.
    [[nodiscard]] static std::unique_ptr<ChartSurface> make_sankey(rendering::rhi::Device& device,
                                                                   path::PathRasterizer& rasterizer,
                                                                   const SankeyChartConfig& config,
                                                                   std::string label = {});
    [[nodiscard]] SankeyChartRaster* sankey() noexcept;

    // Replaces an options surface's spec and redraws on the next update(). False, with the old spec
    // kept, for a spec with an Error diagnostic and for a surface that is not an options chart;
    // `diagnostics` receives the validation list.
    [[nodiscard]] bool set_spec(const ChartSpec& spec,
                                std::vector<ChartDiagnostic>* diagnostics = nullptr);

    // Chart animation (options, pie, line and area surfaces when their config opts in; sparkline
    // surfaces are static and answer false). Line and area animate only their first draw. The host
    // calls advance(dt_ms) once per frame while animating() and then update(): advance() only moves
    // the tween, update() redraws and uploads what it changed. A static chart, an idle tween and
    // a non-positive dt do nothing, so nothing is scheduled and nothing is presented. Use either
    // ChartSurfaceHost::tick (which advances every attached surface) or tick_chart_surface, not
    // both, or time runs twice.
    bool advance(double dt_ms);
    [[nodiscard]] bool animating() const noexcept;
    // The host's prefers-reduced-motion preference: animation shows its end state at once.
    void set_reduced_motion(bool reduced);

    // Hover emphasis for options (bar, scatter, bubble) and pie surfaces: `x`, `y` are in raster
    // pixels (the space of quads(); divide a node-local pointer by the box-to-raster scale first).
    // The item under the point is emphasised by a short tween that advance() runs; a miss clears
    // it. True when the hovered item changed, so the host should call update() (and, while
    // animating(), advance()). Line, area and sparkline surfaces have no hover (the nearest-sample
    // crosshair of chart_probe.hpp is the overlay's job) and answer false. Hover works with
    // animations off too, then instantly.
    bool set_hover_point(float x, float y);
    bool clear_hover();
    // Interaction controller of an options surface (legend, zoom, brush, tooltip, keyboard, events;
    // docs/design/chart-interaction.md); null for every other kind. update() pushes its effective
    // spec to the raster, advance() runs its zoom tween, and set_hover_point / clear_hover feed its
    // tooltip. The developer's spec lives in it: set_spec() replaces its base.
    [[nodiscard]] ChartInteraction* interaction() noexcept {
        return interaction_.get();
    }
    [[nodiscard]] const ChartInteraction* interaction() const noexcept {
        return interaction_.get();
    }
    // The scene the raster drew last (options surfaces; null otherwise): plot rectangle, bars,
    // marks, line points in raster pixels.
    [[nodiscard]] const OptionsChartScene* options_scene() const noexcept;
    // Opacity of the picture: below 1 while an area chart fades in during its initial draw.
    [[nodiscard]] float opacity() const noexcept;

    ~ChartSurface();
    ChartSurface(const ChartSurface&) = delete;
    ChartSurface& operator=(const ChartSurface&) = delete;

    // The handle developer C++ appends samples to; the surface only reads it. An options surface
    // has no series ring (series_count() is 0): calling series() on it is undefined. `series()` is
    // the first series; a multi-series line or area surface (LineChartConfig::extra_series, issue
    // #1117) has one ring per series, all of `series_capacity` samples, reached by index.
    [[nodiscard]] ChartSeriesRing& series(std::size_t index = 0) noexcept {
        return rings_[index];
    }
    [[nodiscard]] const ChartSeriesRing& series(std::size_t index = 0) const noexcept {
        return rings_[index];
    }
    [[nodiscard]] std::size_t series_count() const noexcept {
        return rings_.size();
    }
    // Sets series `index` to a single current value by appending it on an internal clock (a pie
    // slice's value). False for an index out of range.
    bool set_value(std::size_t index, float value) noexcept;

    // Brings the raster and texture up to date with the series. Never throws: a failure is
    // reported and retried next call.
    [[nodiscard]] ChartSurfaceUpdate update() noexcept;

    // Rebuilds the raster and texture at a new pixel size (sparkline, line, area, pie and options
    // surfaces; a line chart's wider raster shows more history). The next update() draws the end
    // state without replaying the reveal. True when the size is unchanged; false, with the old
    // picture kept, for another kind or a size the raster refuses. A refused texture leaves none.
    [[nodiscard]] bool resize(rendering::rhi::Device& device, std::uint32_t width,
                              std::uint32_t height) noexcept;
    // The texture contents are untrusted (a lost or recreated device): the next update() redraws
    // and uploads every column.
    void invalidate() noexcept;
    // Device loss: creates a fresh texture on `device` and invalidates. False (and the surface
    // keeps no texture, so update() reports failed) when the device refuses the texture.
    [[nodiscard]] bool recreate_texture(rendering::rhi::Device& device) noexcept;

    [[nodiscard]] const rendering::rhi::Texture* texture() const noexcept {
        return texture_.get();
    }
    [[nodiscard]] rendering::rhi::Texture* texture() noexcept {
        return texture_.get();
    }
    [[nodiscard]] ChartRasterQuads quads() const noexcept;
    [[nodiscard]] std::uint32_t width() const noexcept;
    [[nodiscard]] std::uint32_t height() const noexcept;

    void set_label(std::string label) {
        label_ = std::move(label);
    }
    // Role, label and a value text built from the series; allocates, so call it for the
    // accessibility tree, not per frame.
    [[nodiscard]] ChartSurfaceAccessibility accessibility() const;

    [[nodiscard]] const Stats& stats() const noexcept {
        return stats_;
    }

    // Implementation seam (Sparkline or Line raster); public only so the .cpp can derive from it.
    class Source;

private:
    ChartSurface(std::size_t series_capacity, std::size_t series_count, std::string label);

    bool create_texture(rendering::rhi::Device& device) noexcept;

    std::vector<ChartSeriesRing> rings_;
    double value_clock_ = 0.0;
    std::string label_;
    std::unique_ptr<Source> source_;
    std::unique_ptr<ChartInteraction> interaction_;
    std::unique_ptr<rendering::rhi::Texture> texture_;
    Stats stats_;
};

} // namespace tessera::ui::chart
