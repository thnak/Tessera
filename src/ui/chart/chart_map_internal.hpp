// SPDX-License-Identifier: MIT
//
// Internal helpers shared by the map scene builders (chart_map_scene*.cpp). Not installed.

#pragma once

#include "tessera/ui/chart/chart_companion_text.hpp"
#include "tessera/ui/chart/chart_map.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace tessera::ui::chart::map_detail {

namespace path = tessera::rendering::path;
using tessera::rendering::rhi::Rect;

inline constexpr float kInset = 8.0f;

struct Ctx {
    const MapSpec& spec;
    const MapPack& pack;
    const ChartTextContext& text;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    ChartTextPalette tp;

    [[nodiscard]] bool has_text() const noexcept {
        return text.backend != nullptr;
    }
    [[nodiscard]] float s() const noexcept {
        return text.scale > 0.0f ? text.scale : 1.0f;
    }
    [[nodiscard]] float measure(const std::string& t, float logical_px) const {
        return has_text() ? text.backend->width(t, logical_px * s())
                          : 0.6f * logical_px * s() * static_cast<float>(chart_utf8_length(t));
    }
    [[nodiscard]] float ascent(float logical_px) const {
        return has_text() ? text.backend->ascent(logical_px * s()) : 0.8f * logical_px * s();
    }
    [[nodiscard]] std::string number(double v) const {
        return format_chart_number(v, spec.options.value_format, 2);
    }
};

[[nodiscard]] path::Rgba8 neutral_fill(bool dark) noexcept;
[[nodiscard]] bool point_in_ring(const std::vector<path::PointF>& ring, path::PointF p) noexcept;
[[nodiscard]] double distance_to_segment(path::PointF p, path::PointF a, path::PointF b) noexcept;
[[nodiscard]] Rect bounds_of(const std::vector<path::PointF>& pts) noexcept;
void link_neighbours(MapScene& scene);
void mirror_scene(MapScene& scene, float width);

inline void add_label(MapScene& scene, const Ctx& c, std::string text, float x, float baseline,
                      ChartTextAnchor anchor, float logical_px, path::Rgba8 color) {
    if (!c.has_text() || text.empty()) {
        return;
    }
    scene.labels.push_back(
        chart_text_run(std::move(text), logical_px * c.s(), x, baseline, anchor, color));
}

// Flow items and markers (chart_map_scene_flow.cpp).
void build_flows(const Ctx& c, MapScene& scene, const MapGeometry& geometry,
                 const MapTransform& transform);
// Title, breadcrumb and legend (chart_map_scene_chrome.cpp). `top` and `bottom` receive the
// margins the chrome reserves; the legend is placed once the plot and the scale are known.
void place_title_and_crumbs(const Ctx& c, MapScene& scene, const MapDrillState& drill, float& top);
void place_legend(const Ctx& c, MapScene& scene, float y_top, double bubble_max);
[[nodiscard]] float legend_height(const Ctx& c);

} // namespace tessera::ui::chart::map_detail
