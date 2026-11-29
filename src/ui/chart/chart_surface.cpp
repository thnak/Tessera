// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_raster_upload.hpp"
#include "tessera/ui/chart/chart_surface.hpp"

#include <algorithm>
#include <exception>
#include <format>
#include <span>
#include <stdexcept>
#include <utility>

namespace tessera::ui::chart {

namespace rhi = tessera::rendering::rhi;

class ChartSurface::Source {
public:
    virtual ~Source() = default;
    [[nodiscard]] virtual ChartRasterUpdate update(std::span<const ChartSeriesRing> rings) = 0;
    virtual void invalidate() noexcept = 0;
    [[nodiscard]] virtual const std::uint8_t* pixels() const noexcept = 0;
    [[nodiscard]] virtual std::uint32_t width() const noexcept = 0;
    [[nodiscard]] virtual std::uint32_t height() const noexcept = 0;
    [[nodiscard]] virtual ChartRasterQuads quads() const noexcept = 0;
};

namespace {

class SparklineSource final : public ChartSurface::Source {
public:
    SparklineSource(path::PathRasterizer& rasterizer, const SparklineConfig& config)
        : raster_(rasterizer, config) {}
    ChartRasterUpdate update(std::span<const ChartSeriesRing> rings) override {
        return raster_.update(rings.front());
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

private:
    SparklineRaster raster_;
};

class LineSource final : public ChartSurface::Source {
public:
    LineSource(path::PathRasterizer& rasterizer, const LineChartConfig& config)
        : raster_(rasterizer, config) {}
    ChartRasterUpdate update(std::span<const ChartSeriesRing> rings) override {
        return raster_.update(rings);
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
        return raster_.quads();
    }

private:
    LineChartRaster raster_;
};

} // namespace

ChartSurface::ChartSurface(std::size_t series_capacity, std::size_t series_count, std::string label)
    : label_(std::move(label)) {
    rings_.reserve(series_count);
    for (std::size_t i = 0; i < series_count; ++i) {
        rings_.emplace_back(series_capacity); // reserve() first: a ring is move-only
    }
}

ChartSurface::~ChartSurface() = default;

std::unique_ptr<ChartSurface> ChartSurface::make_sparkline(rhi::Device& device,
                                                           path::PathRasterizer& rasterizer,
                                                           const SparklineConfig& config,
                                                           std::size_t series_capacity,
                                                           std::string label) {
    std::unique_ptr<ChartSurface> surface(new ChartSurface(series_capacity, 1, std::move(label)));
    surface->source_ = std::make_unique<SparklineSource>(rasterizer, config);
    if (!surface->create_texture(device)) {
        throw std::runtime_error("ChartSurface: the device refused the chart texture");
    }
    return surface;
}

std::unique_ptr<ChartSurface> ChartSurface::make_line(rhi::Device& device,
                                                      path::PathRasterizer& rasterizer,
                                                      const LineChartConfig& config,
                                                      std::size_t series_capacity,
                                                      std::string label) {
    std::unique_ptr<ChartSurface> surface(
        new ChartSurface(series_capacity, 1 + config.extra_series.size(), std::move(label)));
    surface->source_ = std::make_unique<LineSource>(rasterizer, config);
    if (!surface->create_texture(device)) {
        throw std::runtime_error("ChartSurface: the device refused the chart texture");
    }
    return surface;
}

std::unique_ptr<ChartSurface>
ChartSurface::make_area(rhi::Device& device, path::PathRasterizer& rasterizer,
                        LineChartConfig config, std::size_t series_capacity, std::string label) {
    if (!config.fill.has_value()) {
        config.fill =
            path::Rgba8{config.stroke.color.r, config.stroke.color.g, config.stroke.color.b, 64};
    }
    return make_line(device, rasterizer, config, series_capacity, std::move(label));
}

bool ChartSurface::create_texture(rhi::Device& device) noexcept {
    try {
        rhi::TextureDesc desc{{source_->width(), source_->height()}};
        desc.format = rhi::TextureFormat::R8G8B8A8Unorm;
        desc.filter = rhi::Filter::Nearest;
        texture_ = device.create_texture(desc);
    } catch (const std::exception&) {
        texture_.reset();
    }
    if (texture_ == nullptr) {
        return false;
    }
    ++stats_.texture_creations;
    source_->invalidate();
    return true;
}

bool ChartSurface::recreate_texture(rhi::Device& device) noexcept {
    texture_.reset();
    return create_texture(device);
}

void ChartSurface::invalidate() noexcept {
    source_->invalidate();
}

ChartSurfaceUpdate ChartSurface::update() noexcept {
    ++stats_.updates;
    ChartSurfaceUpdate result;
    if (texture_ == nullptr) {
        result.failed = true;
        return result;
    }
    ChartRasterUpdate raster;
    try {
        raster = source_->update(rings_);
        result.changed = raster.changed;
        result.failed = raster.failed;
        if (!raster.failed && raster.changed) {
            upload_chart_raster(*texture_, source_->pixels(), source_->width(), source_->height(),
                                raster);
            result.full = raster.full;
            result.bands = raster.band_count;
            for (std::uint32_t i = 0; i < raster.band_count; ++i) {
                result.bytes +=
                    static_cast<std::uint64_t>(raster.bands[i].width) * source_->height() * 4U;
            }
            stats_.uploads += raster.band_count;
            stats_.bytes_uploaded += result.bytes;
            stats_.full_uploads += raster.full ? 1U : 0U;
        }
    } catch (const std::exception&) {
        // A failed upload leaves the texture partly stale: redraw and re-upload everything.
        result.failed = true;
        source_->invalidate();
    }
    return result;
}

ChartRasterQuads ChartSurface::quads() const noexcept {
    return source_->quads();
}

std::uint32_t ChartSurface::width() const noexcept {
    return source_->width();
}

std::uint32_t ChartSurface::height() const noexcept {
    return source_->height();
}

ChartSurfaceAccessibility ChartSurface::accessibility() const {
    ChartSurfaceAccessibility a;
    a.label = label_;
    for (std::size_t i = 0; i < rings_.size(); ++i) {
        const ChartSeriesRing& ring = rings_[i];
        if (ring.empty()) {
            continue;
        }
        float lo = ring.oldest().value;
        float hi = lo;
        for (const ChartSample& sample : ring) {
            lo = std::min(lo, sample.value);
            hi = std::max(hi, sample.value);
        }
        if (!a.value.empty()) {
            a.value += "; ";
        }
        if (rings_.size() > 1) {
            a.value += std::format("series {}: ", i + 1);
        }
        a.value += std::format("latest {:g}, range {:g} to {:g}, {} samples", ring.newest().value,
                               lo, hi, ring.size());
    }
    if (a.value.empty()) {
        a.value = "no data";
    }
    return a;
}

} // namespace tessera::ui::chart
