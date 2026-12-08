// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/options_chart.hpp"

#include <format>
#include <stdexcept>
#include <utility>

namespace tessera::ui::chart {
namespace {

bool drawable_type(ChartType type) noexcept {
    return type == ChartType::Bar || type == ChartType::Scatter || type == ChartType::Bubble;
}

// The first reason the spec cannot be drawn by this raster, or empty.
std::string refusal(const ChartSpec& spec, const std::vector<ChartDiagnostic>& diagnostics) {
    if (!drawable_type(spec.type)) {
        return std::format("TESSERA_CHART_TYPE_UNSUPPORTED options: type {} is drawn by its own "
                           "ChartSurface factory",
                           chart_type_name(spec.type));
    }
    for (const ChartDiagnostic& d : diagnostics) {
        if (d.severity == ChartDiagnosticSeverity::Error) {
            return d.code + " " + d.path + ": " + d.message;
        }
    }
    return {};
}

} // namespace

OptionsChartRaster::OptionsChartRaster(path::PathRasterizer& rasterizer,
                                       const OptionsChartConfig& config)
    : rasterizer_(&rasterizer),
      config_(config) {
    if (config_.width == 0 || config_.height == 0 || config_.width > kMaxChartRasterWidth ||
        config_.height > kMaxChartRasterHeight ||
        static_cast<std::uint64_t>(config_.width) * config_.height * 4ULL > kMaxChartRasterBytes) {
        throw std::invalid_argument("options chart raster size is zero or over the budget");
    }
    if (const std::string why = refusal(config_.spec, validate_chart_options(config_.spec));
        !why.empty()) {
        throw std::invalid_argument(why);
    }
    pixels_.resize(static_cast<std::size_t>(config_.width) * config_.height * 4U);
}

bool OptionsChartRaster::set_spec(const ChartSpec& spec, std::vector<ChartDiagnostic>* out) {
    std::vector<ChartDiagnostic> diagnostics = validate_chart_options(spec);
    const bool ok = refusal(spec, diagnostics).empty();
    if (out != nullptr) {
        *out = std::move(diagnostics);
    }
    if (ok) {
        config_.spec = spec;
        invalid_ = true;
    }
    return ok;
}

ChartRasterUpdate OptionsChartRaster::update() {
    ChartRasterUpdate result;
    if (!invalid_ && rendered_) {
        return result;
    }
    scene_ = build_options_chart_scene(config_.spec, config_.width, config_.height);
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
    rendered_ = !result.failed;
    invalid_ = result.failed;
    return result;
}

} // namespace tessera::ui::chart
