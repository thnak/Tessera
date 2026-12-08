// SPDX-License-Identifier: MIT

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

std::vector<path::PathShape>
options_chart_animated_shapes(const ChartSpec& spec, const OptionsChartScene& scene,
                              std::span<const ChartTweenRecord> records) {
    const std::size_t keep = std::min(scene.static_shapes, scene.shapes.size());
    std::vector<path::PathShape> shapes(scene.shapes.begin(),
                                        scene.shapes.begin() + static_cast<std::ptrdiff_t>(keep));
    const OptionsChartPalette pal = options_chart_palette(spec.options);
    const std::size_t count = spec.series.size();
    if (count == 0 || pal.series.empty()) {
        return shapes;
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
                draws.push_back({*slot, rec.key % kOptionsChartKeyStride, rect, rec.opacity});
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
    std::vector<path::PathShape> faded; // records not fully opaque: one shape each
    for (const ChartTweenRecord& rec : records) {
        const auto slot = options_chart_series_slot(spec, rec.key / kOptionsChartKeyStride);
        if (!slot || !(rec.radius > 0.0f) || !(rec.opacity > 0.0f)) {
            continue;
        }
        const std::size_t s = *slot;
        path::Path* target = &per_series[s].path;
        if (rec.opacity < 1.0f) {
            faded.push_back(
                detail::solid(detail::with_opacity(detail::mark_color(spec, pal, s), rec.opacity)));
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

} // namespace tessera::ui::chart
