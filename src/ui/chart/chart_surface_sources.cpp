// SPDX-License-Identifier: MIT
//
// The Sparkline, Line, Pie and options sources of ChartSurface (chart_surface_source.hpp). Each
// keeps its config so resize() can rebuild the raster at a new size; the series rings live in the
// surface and the options spec in the raster, so no data is lost.

#include "chart_surface_source.hpp"
#include "tessera/ui/chart/pie_chart.hpp"
#include "tessera/ui/chart/sparkline.hpp"

#include <cmath>
#include <format>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace tessera::ui::chart {
namespace {

class SparklineSource final : public ChartSurface::Source {
public:
    SparklineSource(path::PathRasterizer& rasterizer, const SparklineConfig& config)
        : rasterizer_(rasterizer),
          config_(config),
          raster_(std::make_unique<SparklineRaster>(rasterizer, config)) {}
    bool resize(std::uint32_t width, std::uint32_t height) override {
        SparklineConfig config = config_;
        config.width = width;
        config.height = height;
        auto next = std::make_unique<SparklineRaster>(rasterizer_, config);
        raster_ = std::move(next);
        config_ = std::move(config);
        return true;
    }
    ChartRasterUpdate update(std::span<const ChartSeriesRing> rings) override {
        return raster_->update(rings.front());
    }
    void invalidate() noexcept override {
        raster_->invalidate();
    }
    const std::uint8_t* pixels() const noexcept override {
        return raster_->pixels().data();
    }
    std::uint32_t width() const noexcept override {
        return raster_->width();
    }
    std::uint32_t height() const noexcept override {
        return raster_->height();
    }
    ChartRasterQuads quads() const noexcept override {
        return make_chart_raster_quads(raster_->width(), 0);
    }

private:
    path::PathRasterizer& rasterizer_;
    SparklineConfig config_;
    std::unique_ptr<SparklineRaster> raster_;
};

class LineSource final : public ChartSurface::Source {
public:
    LineSource(path::PathRasterizer& rasterizer, const LineChartConfig& config)
        : rasterizer_(rasterizer),
          config_(config),
          raster_(std::make_unique<LineChartRaster>(rasterizer, config)) {}
    bool resize(std::uint32_t width, std::uint32_t height) override {
        LineChartConfig config = config_;
        config.width = width;
        config.height = height;
        auto next = std::make_unique<LineChartRaster>(rasterizer_, config);
        raster_ = std::move(next);
        config_ = std::move(config);
        // The first-draw reveal already happened: show the end state at the new size.
        raster_->set_reduced_motion(true);
        settle_ = true;
        return true;
    }
    // Only the initial reveal animates; every appended sample shows at once (line_chart.hpp).
    bool advance(double dt_ms) override {
        return raster_->advance(dt_ms);
    }
    bool animating() const noexcept override {
        return raster_->animating();
    }
    void set_reduced_motion(bool reduced) override {
        reduced_ = reduced;
        raster_->set_reduced_motion(reduced);
    }
    float opacity() const noexcept override {
        return raster_->opacity();
    }
    ChartRasterUpdate update(std::span<const ChartSeriesRing> rings) override {
        const ChartRasterUpdate result = raster_->update(rings);
        if (settle_) {
            settle_ = false;
            raster_->set_reduced_motion(reduced_);
        }
        return result;
    }
    void invalidate() noexcept override {
        raster_->invalidate();
    }
    const std::uint8_t* pixels() const noexcept override {
        return raster_->pixels().data();
    }
    std::uint32_t width() const noexcept override {
        return raster_->width();
    }
    std::uint32_t height() const noexcept override {
        return raster_->height();
    }
    ChartRasterQuads quads() const noexcept override {
        return raster_->quads();
    }

private:
    path::PathRasterizer& rasterizer_;
    LineChartConfig config_;
    std::unique_ptr<LineChartRaster> raster_;
    bool reduced_ = false;
    bool settle_ = false;
};

class PieSource final : public ChartSurface::Source {
public:
    PieSource(path::PathRasterizer& rasterizer, const PieChartConfig& config)
        : rasterizer_(rasterizer),
          config_(config),
          raster_(std::make_unique<PieChartRaster>(rasterizer, config)),
          values_(config.colors.size(), 0.0f) {}
    bool resize(std::uint32_t width, std::uint32_t height) override {
        PieChartConfig config = config_;
        config.width = width;
        config.height = height;
        auto next = std::make_unique<PieChartRaster>(rasterizer_, config);
        raster_ = std::move(next);
        config_ = std::move(config);
        // The first-draw reveal already happened: show the end state at the new size.
        raster_->set_reduced_motion(true);
        settle_ = true;
        return true;
    }
    bool advance(double dt_ms) override {
        return raster_->advance(dt_ms);
    }
    bool animating() const noexcept override {
        return raster_->animating();
    }
    void set_reduced_motion(bool reduced) override {
        reduced_ = reduced;
        raster_->set_reduced_motion(reduced);
    }
    bool set_hover_point(path::PointF point) override {
        return raster_->set_hover_point(point);
    }
    bool clear_hover() override {
        return raster_->clear_hover();
    }
    ChartRasterUpdate update(std::span<const ChartSeriesRing> rings) override {
        read(rings);
        const ChartRasterUpdate result = raster_->update(values_);
        if (settle_) {
            settle_ = false;
            raster_->set_reduced_motion(reduced_);
        }
        return result;
    }
    void invalidate() noexcept override {
        raster_->invalidate();
    }
    const std::uint8_t* pixels() const noexcept override {
        return raster_->pixels().data();
    }
    std::uint32_t width() const noexcept override {
        return raster_->width();
    }
    std::uint32_t height() const noexcept override {
        return raster_->height();
    }
    ChartRasterQuads quads() const noexcept override {
        return make_chart_raster_quads(raster_->width(), 0);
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
        const auto& labels = raster_->config().labels;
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

    path::PathRasterizer& rasterizer_;
    PieChartConfig config_;
    std::unique_ptr<PieChartRaster> raster_;
    bool reduced_ = false;
    bool settle_ = false;
    std::vector<float> values_;
};

class OptionsSource final : public ChartSurface::Source {
public:
    OptionsSource(path::PathRasterizer& rasterizer, const OptionsChartConfig& config)
        : rasterizer_(rasterizer),
          config_(config),
          raster_(std::make_unique<OptionsChartRaster>(rasterizer, config)) {}
    bool resize(std::uint32_t width, std::uint32_t height) override {
        OptionsChartConfig config = config_;
        config.width = width;
        config.height = height;
        config.spec = raster_->spec();
        auto next = std::make_unique<OptionsChartRaster>(rasterizer_, config);
        raster_ = std::move(next);
        config_ = std::move(config);
        // The first-draw reveal already happened: show the end state at the new size.
        raster_->set_reduced_motion(true);
        settle_ = true;
        return true;
    }
    ChartRasterUpdate update(std::span<const ChartSeriesRing>) override {
        const ChartRasterUpdate result = raster_->update();
        if (settle_) {
            settle_ = false;
            raster_->set_reduced_motion(reduced_);
        }
        return result;
    }
    void invalidate() noexcept override {
        raster_->invalidate();
    }
    const std::uint8_t* pixels() const noexcept override {
        return raster_->pixels().data();
    }
    std::uint32_t width() const noexcept override {
        return raster_->width();
    }
    std::uint32_t height() const noexcept override {
        return raster_->height();
    }
    ChartRasterQuads quads() const noexcept override {
        return make_chart_raster_quads(raster_->width(), 0);
    }
    std::string describe(std::span<const ChartSeriesRing>) const override {
        return describe_options_chart(raster_->spec());
    }
    bool set_spec(const ChartSpec& spec, std::vector<ChartDiagnostic>* diagnostics) override {
        return raster_->set_spec(spec, diagnostics);
    }
    bool advance(double dt_ms) override {
        return raster_->advance(dt_ms);
    }
    bool animating() const noexcept override {
        return raster_->animating();
    }
    void set_reduced_motion(bool reduced) override {
        reduced_ = reduced;
        raster_->set_reduced_motion(reduced);
    }
    bool set_hover_point(path::PointF point) override {
        return raster_->set_hover_point(point);
    }
    bool clear_hover() override {
        return raster_->clear_hover();
    }
    const OptionsChartRaster* options_raster() const noexcept override {
        return raster_.get();
    }
    bool set_overlay(const ChartOverlayModel& model) override {
        return raster_->set_overlay(model);
    }

private:
    path::PathRasterizer& rasterizer_;
    OptionsChartConfig config_;
    std::unique_ptr<OptionsChartRaster> raster_;
    bool reduced_ = false;
    bool settle_ = false;
};

} // namespace

std::unique_ptr<ChartSurface::Source> make_sparkline_source(path::PathRasterizer& rasterizer,
                                                            const SparklineConfig& config) {
    return std::make_unique<SparklineSource>(rasterizer, config);
}

std::unique_ptr<ChartSurface::Source> make_line_source(path::PathRasterizer& rasterizer,
                                                       const LineChartConfig& config) {
    return std::make_unique<LineSource>(rasterizer, config);
}

std::unique_ptr<ChartSurface::Source> make_pie_source(path::PathRasterizer& rasterizer,
                                                      const PieChartConfig& config) {
    return std::make_unique<PieSource>(rasterizer, config);
}

std::unique_ptr<ChartSurface::Source> make_options_source(path::PathRasterizer& rasterizer,
                                                          const OptionsChartConfig& config) {
    return std::make_unique<OptionsSource>(rasterizer, config);
}

} // namespace tessera::ui::chart
