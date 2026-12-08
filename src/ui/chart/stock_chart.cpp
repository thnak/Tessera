// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/stock_chart.hpp"
#include "tessera/ui/chart/stock_chart_text.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace tessera::ui::chart {
namespace {

std::string first_error(const std::vector<ChartDiagnostic>& diagnostics) {
    for (const ChartDiagnostic& d : diagnostics) {
        if (d.severity == ChartDiagnosticSeverity::Error) {
            return d.code + " " + d.path + ": " + d.message;
        }
    }
    return {};
}

} // namespace

StockChartRaster::StockChartRaster(path::PathRasterizer& rasterizer, const StockChartConfig& config)
    : rasterizer_(&rasterizer),
      config_(config) {
    if (config_.width == 0 || config_.height == 0 || config_.width > kMaxChartRasterWidth ||
        config_.height > kMaxChartRasterHeight ||
        static_cast<std::uint64_t>(config_.width) * config_.height * 4ULL > kMaxChartRasterBytes) {
        throw std::invalid_argument("stock chart raster size is zero or over the budget");
    }
    if (const std::string why = first_error(validate_stock_chart(config_.spec)); !why.empty()) {
        throw std::invalid_argument(why);
    }
    pixels_.resize(static_cast<std::size_t>(config_.width) * config_.height * 4U);
}

bool StockChartRaster::set_spec(const StockChartSpec& spec, std::vector<ChartDiagnostic>* out) {
    std::vector<ChartDiagnostic> diagnostics = validate_stock_chart(spec);
    const bool ok = !has_chart_errors(diagnostics);
    if (out != nullptr) {
        *out = std::move(diagnostics);
    }
    if (ok) {
        config_.spec = spec;
        invalid_ = true;
    }
    return ok;
}

StockAppendResult StockChartRaster::append(const StockBar& bar) {
    const StockAppendResult result =
        stock_append(config_.spec.bars, bar, config_.spec.options.max_bars);
    if (result != StockAppendResult::Rejected) {
        invalid_ = true;
    }
    return result;
}

std::optional<StockReadout> StockChartRaster::readout_at(float x) const noexcept {
    if (!scene_ready_) {
        return std::nullopt;
    }
    return stock_readout_at(config_.spec.bars, scene_.centers, x, 0.5f * scene_.band);
}

ChartRasterUpdate StockChartRaster::update() {
    ChartRasterUpdate result;
    if (!invalid_ && rendered_) {
        return result;
    }
    StockTextInset inset;
    if (config_.text.backend != nullptr) {
        // The label room depends on the labels, which depend on the scene: measure on a scene with
        // no inset (the ticks do not depend on the margins), then build the real one.
        inset = stock_chart_text_inset(
            config_.spec, build_stock_chart_scene(config_.spec, config_.width, config_.height),
            config_.text);
    }
    scene_ = build_stock_chart_scene(config_.spec, config_.width, config_.height, inset);
    scene_ready_ = true;
    const path::Rgba8 bg = config_.background;
    for (std::size_t i = 0; i + 3 < pixels_.size(); i += 4) {
        pixels_[i] = bg.r;
        pixels_[i + 1] = bg.g;
        pixels_[i + 2] = bg.b;
        pixels_[i + 3] = bg.a;
    }
    result.changed = true;
    result.full = true;
    result.band_count = 1;
    result.bands[0] = ChartColumnBand{0, config_.width};
    if (!scene_.shapes.empty()) {
        const path::RasterTarget target{std::span<std::uint8_t>(pixels_.data(), pixels_.size()),
                                        config_.width, config_.height, config_.width * 4U};
        result.failed = !rasterizer_->rasterize(scene_.shapes, target).has_value();
    }
    if (!result.failed && config_.text.backend != nullptr) {
        const std::vector<ChartTextRun> runs =
            stock_chart_text_runs(config_.spec, scene_, config_.text,
                                  stock_chart_text_palette(config_.spec), config_.width);
        draw_chart_text(*config_.text.backend, runs, pixels_, config_.width, config_.height);
    }
    rendered_ = !result.failed;
    invalid_ = result.failed;
    return result;
}

} // namespace tessera::ui::chart
