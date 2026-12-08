// SPDX-License-Identifier: MIT
//
// Internal helpers shared by the matrix scene builders (chart_matrix_scene*.cpp). Not installed.

#pragma once

#include "tessera/ui/chart/chart_companion_text.hpp"
#include "tessera/ui/chart/chart_matrix.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace tessera::ui::chart::matrix_detail {

namespace path = tessera::rendering::path;
using tessera::rendering::rhi::Rect;

inline constexpr float kInset = 8.0f; // logical pixels around the plot

struct Ctx {
    const MatrixSpec& spec;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    const ChartTextContext& text;
    bool dark = false;
    ChartTextPalette tp;
    std::vector<path::Rgba8> palette;
    path::Rgba8 grid;
    path::Rgba8 axis;

    [[nodiscard]] bool has_text() const noexcept {
        return text.backend != nullptr;
    }
    [[nodiscard]] float s() const noexcept {
        return text.scale > 0.0f ? text.scale : 1.0f;
    }
    // Width of a run in raster pixels at a logical font size.
    [[nodiscard]] float measure(const std::string& t, float logical_px) const {
        return has_text() ? text.backend->width(t, logical_px * s())
                          : 0.6f * logical_px * s() * static_cast<float>(chart_utf8_length(t));
    }
    [[nodiscard]] float ascent(float logical_px) const {
        return has_text() ? text.backend->ascent(logical_px * s()) : 0.8f * logical_px * s();
    }
    [[nodiscard]] path::Rgba8 series_color(std::size_t i) const {
        return palette.empty() ? path::Rgba8{90, 120, 170, 255} : palette[i % palette.size()];
    }
};

inline void add_label(MatrixScene& scene, const Ctx& c, std::string text, float x, float baseline,
                      ChartTextAnchor anchor, float logical_px, path::Rgba8 color,
                      float rotation = 0.0f) {
    if (!c.has_text() || text.empty()) {
        return;
    }
    scene.labels.push_back(
        chart_text_run(std::move(text), logical_px * c.s(), x, baseline, anchor, color, rotation));
}

// The plot rectangle left by the title, axis labels and legend; the builders compute the label
// sizes first and hand the margins here.
struct Margins {
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;
};

[[nodiscard]] inline Rect plot_from(const Ctx& c, const Margins& m) {
    const float w = static_cast<float>(c.width);
    const float h = static_cast<float>(c.height);
    const float x = m.left;
    const float y = m.top;
    return Rect{x, y, std::max(0.0f, w - x - m.right), std::max(0.0f, h - y - m.bottom)};
}

// The title above the plot; returns the height it takes (0 without text or title).
[[nodiscard]] float place_title(MatrixScene& scene, const Ctx& c);
// A legend row of (swatch, name) entries centred under or over the plot; returns the height used.
struct LegendItem {
    path::Rgba8 color;
    std::string text;
};
[[nodiscard]] float place_legend_row(MatrixScene& scene, const Ctx& c,
                                     const std::vector<LegendItem>& items, float y_top);
[[nodiscard]] std::string value_text(const Ctx& c, double v);

// Keyboard neighbours of a regular grid of `rows` x `cols` items starting at `first`.
void link_grid(MatrixScene& scene, std::size_t first, std::size_t rows, std::size_t cols);

void build_heatmap(Ctx& c, MatrixScene& scene);
void build_treemap(Ctx& c, MatrixScene& scene);
void build_boxplot(Ctx& c, MatrixScene& scene);
void build_range_bars(Ctx& c, MatrixScene& scene);
void build_range_area(Ctx& c, MatrixScene& scene);

} // namespace tessera::ui::chart::matrix_detail
