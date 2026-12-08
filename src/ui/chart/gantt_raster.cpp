// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_raster.hpp"
#include "tessera/ui/chart/gantt_raster.hpp"

#include <algorithm>

namespace tessera::ui::chart {

GanttRaster::GanttRaster(path::PathRasterizer& rasterizer, std::uint32_t width,
                         std::uint32_t height)
    : rasterizer_(&rasterizer),
      width_(width),
      height_(height) {
    valid_ = width > 0 && height > 0 && width <= kMaxChartRasterWidth &&
             height <= kMaxChartRasterHeight &&
             static_cast<std::uint64_t>(width) * height * 4ULL <= kMaxChartRasterBytes;
    if (valid_) {
        pixels_.assign(static_cast<std::size_t>(width) * height * 4U, 0);
    }
}

GanttRasterUpdate GanttRaster::update(const GanttLayout& layout, const GanttStyle& style,
                                      const ChartTextOverlay& text) {
    GanttRasterUpdate result;
    if (!valid_) {
        result.failed = true;
        return result;
    }
    const std::vector<path::PathShape> shapes = gantt_shapes(layout, style);
    const std::uint32_t background = (static_cast<std::uint32_t>(style.background.r) << 24) |
                                     (static_cast<std::uint32_t>(style.background.g) << 16) |
                                     (static_cast<std::uint32_t>(style.background.b) << 8) |
                                     style.background.a;
    const std::uint64_t hash = gantt_shapes_hash(shapes);
    const std::uint64_t text_hash = text.backend != nullptr ? chart_text_runs_hash(text.runs) : 0;
    if (has_drawn_ && hash == last_hash_ && background == last_background_ &&
        text_hash == last_text_hash_) {
        return result;
    }
    for (std::size_t i = 0; i < pixels_.size(); i += 4) {
        pixels_[i] = style.background.r;
        pixels_[i + 1] = style.background.g;
        pixels_[i + 2] = style.background.b;
        pixels_[i + 3] = style.background.a;
    }
    const path::RasterTarget target{std::span<std::uint8_t>(pixels_.data(), pixels_.size()), width_,
                                    height_, width_ * 4U};
    if (!shapes.empty() && !rasterizer_->rasterize(shapes, target).has_value()) {
        has_drawn_ = false;
        result.failed = true;
        return result;
    }
    if (text.backend != nullptr) {
        draw_chart_text(*text.backend, text.runs, pixels_, width_, height_);
    }
    has_drawn_ = true;
    last_hash_ = hash;
    last_text_hash_ = text_hash;
    last_background_ = background;
    ++draws_;
    result.changed = true;
    return result;
}

} // namespace tessera::ui::chart
