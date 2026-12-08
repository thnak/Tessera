// SPDX-License-Identifier: MIT
//
// A retained RGBA8 raster of a Gantt layout drawn through the path seam (any PathRasterizer): the
// background, then gantt_shapes. update() redraws only when the shapes differ from the last draw,
// so an unchanged chart costs a hash, not a rasterization. A text overlay (gantt_text.hpp) is
// composited after the shapes and takes part in the hash. The size obeys the chart raster limits.

#pragma once

#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/ui/chart/chart_companion_text.hpp"
#include "tessera/ui/chart/gantt_draw.hpp"

#include <cstdint>
#include <span>
#include <vector>

namespace tessera::ui::chart {

struct GanttRasterUpdate {
    bool changed = false; // the pixels were redrawn
    bool failed = false;  // the rasterizer refused; the next update() redraws
};

class GanttRaster {
public:
    // A zero or over-limit size makes the raster invalid (valid() is false) and update() fails.
    GanttRaster(path::PathRasterizer& rasterizer, std::uint32_t width, std::uint32_t height);

    [[nodiscard]] bool valid() const noexcept {
        return valid_;
    }
    [[nodiscard]] std::uint32_t width() const noexcept {
        return width_;
    }
    [[nodiscard]] std::uint32_t height() const noexcept {
        return height_;
    }
    [[nodiscard]] std::span<const std::uint8_t> pixels() const noexcept {
        return pixels_;
    }
    [[nodiscard]] std::uint32_t draw_count() const noexcept {
        return draws_;
    }

    [[nodiscard]] GanttRasterUpdate update(const GanttLayout& layout, const GanttStyle& style,
                                           const ChartTextOverlay& text = {});

private:
    path::PathRasterizer* rasterizer_;
    std::uint32_t width_ = 0;
    std::uint32_t height_ = 0;
    bool valid_ = false;
    bool has_drawn_ = false;
    std::uint64_t last_hash_ = 0;
    std::uint64_t last_text_hash_ = 0;
    std::uint32_t last_background_ = 0;
    std::uint32_t draws_ = 0;
    std::vector<std::uint8_t> pixels_;
};

} // namespace tessera::ui::chart
