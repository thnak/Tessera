// SPDX-License-Identifier: MIT
//
// The animated frame of a line or area chart: the series drawn through tweened point records
// (the update tween), cut at the initial-draw reveal, dimmed by the held states, with a marker on
// every hovered or selected point. A frame with records equal to the final scene and reveal 1 has
// exactly the shapes of the static scene (they share append_line_series).

#include "chart_overlay_internal.hpp"
#include "options_chart_internal.hpp"
#include "tessera/ui/chart/options_chart_animation.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace tessera::ui::chart {
namespace detail {
namespace {

// Hovered point marker growth, in pixels beyond the series' own marker size.
constexpr float kHoverMarkerGrow = 3.0f;
constexpr float kActiveMarkerGrow = 2.0f;
constexpr float kMinMarker = 3.0f;

} // namespace

std::vector<path::PathShape> line_frame(std::vector<path::PathShape> shapes, const ChartSpec& spec,
                                        const OptionsChartScene& scene,
                                        std::span<const ChartTweenRecord> records, float reveal,
                                        const StyleCtx& style) {
    const OptionsChartPalette pal = options_chart_palette(spec.options);
    const std::size_t series_count = spec.series.size();
    const std::size_t categories = scene.categories;
    if (series_count == 0 || pal.series.empty() || categories == 0) {
        return shapes;
    }
    const auto n = static_cast<float>(categories);
    std::vector<std::vector<path::PointF>> points(series_count);
    for (std::vector<path::PointF>& row : points) {
        row.resize(categories);
        for (std::size_t i = 0; i < categories; ++i) {
            row[i] = {scene.plot.x + (static_cast<float>(i) + 0.5f) / n * scene.plot.width,
                      std::numeric_limits<float>::quiet_NaN()};
        }
    }
    std::vector<bool> has_selected(series_count, false);
    for (const ChartTweenRecord& rec : records) {
        const auto slot = options_chart_series_slot(spec, rec.key / kOptionsChartKeyStride);
        const std::size_t index = rec.key % kOptionsChartKeyStride;
        if (!slot || index >= categories || rec.life == ChartTweenRecord::Life::Leaving) {
            continue;
        }
        points[*slot][index] = {rec.center.x, rec.y};
        if (std::ranges::binary_search(style.view.selected, rec.key)) {
            has_selected[*slot] = true;
        }
    }
    const ChartStatesOptions& st = spec.options.states;
    for (std::size_t s = 0; s < series_count; ++s) {
        const std::size_t id = options_chart_series_id(spec, s);
        float opacity = 1.0f;
        if (style.hover_strength > 0.0f) { // the series under the pointer stays, the rest recede
            const float held = style.hover_series == id ? style.hover_strength : 0.0f;
            opacity *= chart_state_dim(st.hover, style.hover_strength - held);
        }
        if (!style.view.selected.empty() && !has_selected[s]) {
            opacity *= chart_state_dim(st.active, 1.0f);
        }
        if (style.view.highlight_id.has_value() && style.view.highlight > 0.0f &&
            id != *style.view.highlight_id) {
            opacity *= 1.0f + (kOptionsChartHighlightDim - 1.0f) * style.view.highlight;
        }
        append_line_series(shapes, spec, pal.series[s % pal.series.size()], points[s],
                           scene.baseline, reveal, opacity);
    }
    if (reveal < 1.0f) {
        return shapes; // no point markers while the line is still being drawn
    }
    const OverlayTheme theme = overlay_theme(spec.options);
    const float base = std::max(spec.options.markers.size, kMinMarker);
    for (const ChartTweenRecord& rec : records) {
        const auto slot = options_chart_series_slot(spec, rec.key / kOptionsChartKeyStride);
        const bool selected = std::ranges::binary_search(style.view.selected, rec.key);
        if (!slot || rec.life == ChartTweenRecord::Life::Leaving ||
            !(rec.emphasis > 0.0f || selected) || !std::isfinite(rec.y)) {
            continue;
        }
        const float radius =
            base + std::max(kHoverMarkerGrow * rec.emphasis, selected ? kActiveMarkerGrow : 0.0f);
        const path::PointF center{rec.center.x, rec.y};
        path::PathShape ring = solid(theme.surface);
        append_marker(ring.path, ChartMarkerShape::Circle, center, radius + 1.5f);
        path::PathShape dot =
            solid(chart_apply_tint(pal.series[*slot % pal.series.size()], state_tint(style, rec)));
        append_marker(dot.path, ChartMarkerShape::Circle, center, radius);
        shapes.push_back(std::move(ring));
        shapes.push_back(std::move(dot));
    }
    return shapes;
}

} // namespace detail

std::vector<path::PathShape> options_chart_line_shapes(const ChartSpec& spec,
                                                       const OptionsChartScene& scene,
                                                       std::span<const ChartTweenRecord> records,
                                                       float reveal,
                                                       const OptionsChartStateView& view) {
    const std::size_t keep = std::min(scene.static_shapes, scene.shapes.size());
    std::vector<path::PathShape> shapes(scene.shapes.begin(),
                                        scene.shapes.begin() + static_cast<std::ptrdiff_t>(keep));
    const detail::StyleCtx style = detail::make_style_ctx(spec, view, records);
    return detail::line_frame(std::move(shapes), spec, scene, records,
                              std::clamp(reveal, 0.0f, 1.0f), style);
}

} // namespace tessera::ui::chart
