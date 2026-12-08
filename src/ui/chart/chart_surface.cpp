// SPDX-License-Identifier: MIT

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

class ChartSurface::Source {
public:
    virtual ~Source() = default;
    [[nodiscard]] virtual ChartRasterUpdate update(std::span<const ChartSeriesRing> rings) = 0;
    virtual void invalidate() noexcept = 0;
    [[nodiscard]] virtual const std::uint8_t* pixels() const noexcept = 0;
    [[nodiscard]] virtual std::uint32_t width() const noexcept = 0;
    [[nodiscard]] virtual std::uint32_t height() const noexcept = 0;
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
    // Only the initial reveal animates; every appended sample shows at once (line_chart.hpp).
    bool advance(double dt_ms) override {
        return raster_.advance(dt_ms);
    }
    bool animating() const noexcept override {
        return raster_.animating();
    }
    void set_reduced_motion(bool reduced) override {
        raster_.set_reduced_motion(reduced);
    }
    float opacity() const noexcept override {
        return raster_.opacity();
    }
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

class PieSource final : public ChartSurface::Source {
public:
    PieSource(path::PathRasterizer& rasterizer, const PieChartConfig& config)
        : raster_(rasterizer, config),
          values_(config.colors.size(), 0.0f) {}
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
    ChartRasterUpdate update(std::span<const ChartSeriesRing> rings) override {
        read(rings);
        return raster_.update(values_);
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
    std::string describe(std::span<const ChartSeriesRing> rings) const override {
        std::vector<float> values(rings.size(), 0.0f);
        double total = 0.0;
        for (std::size_t i = 0; i < rings.size(); ++i) {
            const float v = rings[i].empty() ? 0.0f : rings[i].newest().value;
            values[i] = (std::isfinite(v) && v > 0.0f) ? v : 0.0f;
            total += values[i];
        }
        if (!(total > 0.0)) {
            return "no data";
        }
        const auto& labels = raster_.config().labels;
        std::string text;
        for (std::size_t i = 0; i < values.size(); ++i) {
            if (!text.empty()) {
                text += "; ";
            }
            const std::string name = i < labels.size() && !labels[i].empty()
                                         ? labels[i]
                                         : std::format("slice {}", i + 1);
            text += std::format("{}: {:g} ({:.0f}%)", name, values[i], 100.0 * values[i] / total);
        }
        return text;
    }

private:
    void read(std::span<const ChartSeriesRing> rings) noexcept {
        for (std::size_t i = 0; i < rings.size() && i < values_.size(); ++i) {
            values_[i] = rings[i].empty() ? 0.0f : rings[i].newest().value;
        }
    }

    PieChartRaster raster_;
    std::vector<float> values_;
};

class OptionsSource final : public ChartSurface::Source {
public:
    OptionsSource(path::PathRasterizer& rasterizer, const OptionsChartConfig& config)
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
        return describe_options_chart(raster_.spec());
    }
    bool set_spec(const ChartSpec& spec, std::vector<ChartDiagnostic>* diagnostics) override {
        return raster_.set_spec(spec, diagnostics);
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
    const OptionsChartRaster* options_raster() const noexcept override {
        return &raster_;
    }

private:
    OptionsChartRaster raster_;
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

std::unique_ptr<ChartSurface> ChartSurface::make_pie(rhi::Device& device,
                                                     path::PathRasterizer& rasterizer,
                                                     const PieChartConfig& config,
                                                     std::string label) {
    std::unique_ptr<ChartSurface> surface(
        new ChartSurface(1, config.colors.size(), std::move(label)));
    surface->source_ = std::make_unique<PieSource>(rasterizer, config);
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
    surface->source_ = std::make_unique<OptionsSource>(rasterizer, config);
    surface->interaction_ = std::make_unique<ChartInteraction>(config.spec);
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
