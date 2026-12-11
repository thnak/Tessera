// SPDX-License-Identifier: MIT
//
// ChartSurface::make_sankey: the Sankey raster (sankey_chart.hpp) behind the surface interface, so
// a Sankey diagram is hosted, ticked, damaged and made accessible like every other chart kind.

#include "chart_surface_source.hpp"
#include "tessera/ui/chart/chart_surface.hpp"
#include "tessera/ui/chart/sankey_chart.hpp"

#include <memory>
#include <stdexcept>

namespace tessera::ui::chart {
namespace {

class SankeySource final : public ChartSurface::Source {
public:
    SankeySource(path::PathRasterizer& rasterizer, const SankeyChartConfig& config)
        : raster_(rasterizer, config) {}
    ChartRasterUpdate update(std::span<const ChartSeriesRing>) override {
        return raster_.update();
    }
    void invalidate() noexcept override {
        raster_.invalidate();
    }
    const std::uint8_t* pixels() const noexcept override {
        return raster_.pixels().data();
    }
    std::uint32_t width() const noexcept override {
        return raster_.width();
    }
    std::uint32_t height() const noexcept override {
        return raster_.height();
    }
    ChartRasterQuads quads() const noexcept override {
        return make_chart_raster_quads(raster_.width(), 0);
    }
    std::string describe(std::span<const ChartSeriesRing>) const override {
        return raster_.describe();
    }
    bool advance(double dt_ms) override {
        return raster_.advance(dt_ms);
    }
    bool animating() const noexcept override {
        return raster_.animating();
    }
    void set_reduced_motion(bool reduced) override {
        raster_.set_reduced_motion(reduced);
    }
    bool set_hover_point(path::PointF point) override {
        return raster_.set_hover_point(point);
    }
    bool clear_hover() override {
        return raster_.clear_hover();
    }
    SankeyChartRaster* sankey_raster() noexcept override {
        return &raster_;
    }

private:
    SankeyChartRaster raster_;
};

} // namespace

std::unique_ptr<ChartSurface> ChartSurface::make_sankey(rendering::rhi::Device& device,
                                                        path::PathRasterizer& rasterizer,
                                                        const SankeyChartConfig& config,
                                                        std::string label) {
    std::unique_ptr<ChartSurface> surface(new ChartSurface(1, 0, std::move(label)));
    surface->source_ = std::make_unique<SankeySource>(rasterizer, config);
    if (!surface->create_texture(device)) {
        throw std::runtime_error("ChartSurface: the device refused the chart texture");
    }
    return surface;
}

SankeyChartRaster* ChartSurface::sankey() noexcept {
    return source_ != nullptr ? source_->sankey_raster() : nullptr;
}

} // namespace tessera::ui::chart
