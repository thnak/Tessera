// SPDX-License-Identifier: MIT

#include "options_chart_composed.hpp"
#include "options_chart_internal.hpp"
#include "tessera/ui/chart/options_chart_animation.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <utility>

namespace tessera::ui::chart {
namespace {

// Hover emphasis at full strength, in pixels: a bar grows by this on every side, a mark's radius by
// it.
constexpr float kHoverGrowPx = 2.0f;

} // namespace

std::size_t options_chart_series_id(const ChartSpec& spec, std::size_t slot) noexcept {
    return slot < spec.series.size() && spec.series[slot].key != static_cast<std::size_t>(-1)
               ? spec.series[slot].key
               : slot;
}

std::optional<std::size_t> options_chart_series_slot(const ChartSpec& spec,
                                                     std::size_t id) noexcept {
    for (std::size_t slot = 0; slot < spec.series.size(); ++slot) {
        if (options_chart_series_id(spec, slot) == id) {
            return slot;
        }
    }
    return std::nullopt;
}

std::vector<ChartTweenRecord> options_chart_records(const OptionsChartScene& scene) {
    std::vector<ChartTweenRecord> out;
    out.reserve(scene.bars.size() + scene.marks.size());
    for (std::size_t s = 0; s < scene.line_points.size(); ++s) { // line and area: one per point
        for (std::size_t i = 0; i < scene.line_points[s].size(); ++i) {
            const path::PointF p = scene.line_points[s][i];
            if (std::isfinite(p.y)) {
                ChartTweenRecord r;
                r.key = options_chart_key(s, i);
                r.center = p;
                r.y = p.y;
                out.push_back(r);
            }
        }
    }
    for (const ChartBarRect& bar : scene.bars) {
        ChartTweenRecord r;
        r.key = options_chart_key(bar.series, bar.category);
        r.rect = bar.rect;
        out.push_back(r);
    }
    for (std::size_t i = 0; i < scene.marks.size(); ++i) {
        ChartTweenRecord r;
        r.key = options_chart_key(scene.mark_series[i], scene.marks[i].index);
        r.center = scene.marks[i].center;
        r.radius = scene.marks[i].radius;
        out.push_back(r);
    }
    return out;
}

ChartTweenBaseline options_chart_baseline(const OptionsChartScene& scene) {
    return {scene.horizontal ? ChartGrowAxis::Horizontal : ChartGrowAxis::Vertical, scene.baseline};
}

namespace detail {

StyleCtx make_style_ctx(const ChartSpec& spec, const OptionsChartStateView& view,
                        std::span<const ChartTweenRecord> records) {
    StyleCtx c{spec, view, 0.0f, std::nullopt};
    for (const ChartTweenRecord& r : records) {
        if (r.emphasis > c.hover_strength) {
            c.hover_strength = r.emphasis;
            c.hover_series = r.key / kOptionsChartKeyStride;
        }
    }
    return c;
}

float state_opacity(const StyleCtx& c, const ChartTweenRecord& r) {
    const ChartStatesOptions& st = c.spec.options.states;
    float factor = 1.0f;
    if (c.hover_strength > 0.0f) { // the others recede by how far the hovered item has come
        factor *= chart_state_dim(st.hover, c.hover_strength - r.emphasis);
    }
    if (!c.view.selected.empty() && !std::ranges::binary_search(c.view.selected, r.key)) {
        factor *= chart_state_dim(st.active, 1.0f);
    }
    if (c.view.highlight_id.has_value() && c.view.highlight > 0.0f &&
        r.key / kOptionsChartKeyStride != *c.view.highlight_id) {
        factor *= 1.0f + (kOptionsChartHighlightDim - 1.0f) * c.view.highlight;
    }
    return factor;
}

float state_tint(const StyleCtx& c, const ChartTweenRecord& r) {
    const ChartStatesOptions& st = c.spec.options.states;
    float tint = chart_state_tint(st.hover, r.emphasis);
    if (std::ranges::binary_search(c.view.selected, r.key)) {
        tint += chart_state_tint(st.active, 1.0f);
    }
    return std::clamp(tint, -1.0f, 1.0f);
}

} // namespace detail

std::vector<path::PathShape>
options_chart_animated_shapes(const ChartSpec& spec, const OptionsChartScene& scene,
                              std::span<const ChartTweenRecord> records,
                              const OptionsChartStateView& view, std::span<const ChartAxis> axes) {
    if (scene.composed) {
        return detail::composed_animated_shapes(spec, scene, records, axes);
    }
    const std::size_t keep = std::min(scene.static_shapes, scene.shapes.size());
    std::vector<path::PathShape> shapes(scene.shapes.begin(),
                                        scene.shapes.begin() + static_cast<std::ptrdiff_t>(keep));
    const OptionsChartPalette pal = options_chart_palette(spec.options);
    const std::size_t count = spec.series.size();
    if (count == 0 || pal.series.empty()) {
        return shapes;
    }
    const detail::StyleCtx style = detail::make_style_ctx(spec, view, records);
    if (spec.type == ChartType::Line || spec.type == ChartType::Area) {
        return detail::line_frame(std::move(shapes), spec, scene, records, 1.0f, style);
    }
    if (spec.type == ChartType::Bar) {
        std::vector<detail::BarDraw> draws;
        draws.reserve(records.size());
        for (const ChartTweenRecord& rec : records) {
            const float grow = kHoverGrowPx * rec.emphasis;
            const rendering::rhi::Rect rect{rec.rect.x - grow, rec.rect.y - grow,
                                            rec.rect.width + 2.0f * grow,
                                            rec.rect.height + 2.0f * grow};
            const auto slot = options_chart_series_slot(spec, rec.key / kOptionsChartKeyStride);
            if (slot) { // a hidden series' leaving bars are not drawn: the others tween around it
                draws.push_back({*slot, rec.key % kOptionsChartKeyStride, rect,
                                 rec.opacity * detail::state_opacity(style, rec),
                                 detail::state_tint(style, rec)});
            }
        }
        std::ranges::move(detail::make_bar_shapes(spec, pal, scene, draws),
                          std::back_inserter(shapes));
        return shapes;
    }
    std::vector<path::PathShape> per_series;
    per_series.reserve(count);
    for (std::size_t s = 0; s < count; ++s) {
        per_series.push_back(detail::solid(detail::mark_color(spec, pal, s)));
    }
    std::vector<path::PathShape> faded; // records not fully opaque or tinted: one shape each
    for (const ChartTweenRecord& rec : records) {
        const auto slot = options_chart_series_slot(spec, rec.key / kOptionsChartKeyStride);
        const float opacity = rec.opacity * detail::state_opacity(style, rec);
        if (!slot || !(rec.radius > 0.0f) || !(opacity > 0.0f)) {
            continue;
        }
        const std::size_t s = *slot;
        const float tint = detail::state_tint(style, rec);
        path::Path* target = &per_series[s].path;
        if (opacity < 1.0f || tint != 0.0f) {
            faded.push_back(detail::solid(detail::with_opacity(
                chart_apply_tint(detail::mark_color(spec, pal, s), tint), opacity)));
            target = &faded.back().path;
        }
        detail::append_mark(*target, spec, rec.center, rec.radius + kHoverGrowPx * rec.emphasis);
    }
    for (path::PathShape& shape : per_series) {
        if (!shape.path.segments.empty()) {
            shapes.push_back(std::move(shape));
        }
    }
    std::ranges::move(faded, std::back_inserter(shapes));
    return shapes;
}

std::vector<path::PathShape>
options_chart_animated_shapes(const ChartSpec& spec, const OptionsChartScene& scene,
                              std::span<const ChartTweenRecord> records) {
    return options_chart_animated_shapes(spec, scene, records, OptionsChartStateView{});
}

} // namespace tessera::ui::chart
