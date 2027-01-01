// SPDX-License-Identifier: MIT

#include "chart_surface_source.hpp"
#include "tessera/ui/chart/chart_export.hpp"
#include "tessera/ui/chart/chart_interaction.hpp"
#include "tessera/ui/chart/chart_raster_upload.hpp"
#include "tessera/ui/chart/chart_surface.hpp"

#include <algorithm>
#include <cmath>
#include <exception>
#include <format>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

namespace tessera::ui::chart {

namespace rhi = tessera::rendering::rhi;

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
    surface->source_ = make_sparkline_source(rasterizer, config);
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
    surface->source_ = make_line_source(rasterizer, config);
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

std::unique_ptr<ChartSurface> ChartSurface::make_pie(rhi::Device& device,
                                                     path::PathRasterizer& rasterizer,
                                                     const PieChartConfig& config,
                                                     std::string label) {
    std::unique_ptr<ChartSurface> surface(
        new ChartSurface(1, config.colors.size(), std::move(label)));
    surface->source_ = make_pie_source(rasterizer, config);
    if (!surface->create_texture(device)) {
        throw std::runtime_error("ChartSurface: the device refused the chart texture");
    }
    return surface;
}

std::unique_ptr<ChartSurface> ChartSurface::make_options(rhi::Device& device,
                                                         path::PathRasterizer& rasterizer,
                                                         const OptionsChartConfig& config,
                                                         std::string label) {
    std::unique_ptr<ChartSurface> surface(new ChartSurface(1, 0, std::move(label)));
    surface->source_ = make_options_source(rasterizer, config);
    surface->interaction_ = std::make_unique<ChartInteraction>(config.spec);
    surface->interaction_->set_text_context(config.text);
    if (!surface->create_texture(device)) {
        throw std::runtime_error("ChartSurface: the device refused the chart texture");
    }
    return surface;
}

bool ChartSurface::set_spec(const ChartSpec& spec, std::vector<ChartDiagnostic>* diagnostics) {
    if (interaction_ == nullptr) {
        return source_->set_spec(spec, diagnostics);
    }
    // The raster draws the interaction's effective spec; the developer's spec is its base.
    std::vector<ChartDiagnostic> found = validate_chart_options(spec);
    const bool ok = !has_chart_errors(found);
    if (diagnostics != nullptr) {
        *diagnostics = std::move(found);
    }
    if (ok) {
        interaction_->set_base_spec(spec);
    }
    return ok;
}

bool ChartSurface::advance(double dt_ms) {
    const bool zoomed = interaction_ != nullptr && interaction_->advance(dt_ms);
    return source_->advance(dt_ms) || zoomed;
}

bool ChartSurface::animating() const noexcept {
    return source_->animating() || (interaction_ != nullptr && interaction_->animating());
}

void ChartSurface::set_reduced_motion(bool reduced) {
    source_->set_reduced_motion(reduced);
    if (interaction_ != nullptr) {
        interaction_->set_reduced_motion(reduced);
    }
}

bool ChartSurface::set_hover_point(float x, float y) {
    const bool tip = interaction_ != nullptr && interaction_->pointer_move({x, y});
    return source_->set_hover_point({x, y}) || tip;
}

bool ChartSurface::clear_hover() {
    const bool tip = interaction_ != nullptr && interaction_->pointer_leave();
    return source_->clear_hover() || tip;
}

const OptionsChartScene* ChartSurface::options_scene() const noexcept {
    const OptionsChartRaster* r = source_->options_raster();
    return r != nullptr ? &r->scene() : nullptr;
}

float ChartSurface::opacity() const noexcept {
    return source_->opacity();
}

bool ChartSurface::set_value(std::size_t index, float value) noexcept {
    if (index >= rings_.size()) {
        return false;
    }
    value_clock_ += 1.0;
    return rings_[index].append({value_clock_, value});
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

bool ChartSurface::resize(rhi::Device& device, std::uint32_t width, std::uint32_t height) noexcept {
    if (width == source_->width() && height == source_->height()) {
        return true;
    }
    try {
        if (width == 0 || height == 0 || !source_->resize(width, height)) {
            return false;
        }
    } catch (const std::exception&) {
        return false; // the raster refused the size: the old one is kept
    }
    return recreate_texture(device);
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
        // Interaction changes (legend, zoom) reach the raster before it redraws.
        if (interaction_ != nullptr && interaction_->consume_dirty()) {
            (void)source_->set_spec(interaction_->effective_spec(), nullptr);
        }
        if (interaction_ != nullptr) {
            (void)source_->set_overlay(interaction_->overlay_model());
        }
        raster = source_->update(rings_);
        if (const OptionsChartRaster* r = source_->options_raster()) {
            interaction_->set_drawn(&r->spec(), &r->scene());
        }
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
    a.value = source_->describe(rings_);
    a.live = interaction_ != nullptr ? interaction_->live_text() : std::string{};
    if (const OptionsChartRaster* options = source_->options_raster()) {
        a.data_table = chart_data_table_text(chart_data_table(options->spec()));
    }
    if (const auto* map = const_cast<ChartSurface*>(this)->map()) {
        a.live = map->live_text();
        const MapDataTable table = map->data_table();
        for (const std::string& h : table.header) {
            a.data_table += (a.data_table.empty() ? "" : "\t") + h;
        }
        for (const auto& row : table.rows) {
            a.data_table += '\n';
            for (std::size_t i = 0; i < row.size(); ++i) {
                a.data_table += (i == 0 ? "" : "\t") + row[i];
            }
        }
    }
    if (const auto* sankey = const_cast<ChartSurface*>(this)->sankey()) {
        a.data_table = sankey->data_table_text();
    }
    if (!a.value.empty()) {
        return a;
    }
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
