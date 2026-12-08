// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/options_chart_animation.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <utility>

namespace tessera::ui::chart {
namespace {

using path::PointF;
using path::SegmentKind;
using rendering::rhi::Rect;

constexpr float kCircleKappa = 0.5522847498f;
// Hover emphasis at full strength, in pixels: a bar grows by this on every side, a mark's radius by
// it.
constexpr float kHoverGrowPx = 2.0f;

// The same subpath shapes as the static scene (options_chart_scene.cpp), so equal records draw
// equal paths.
void add_rect(path::Path& p, const Rect& r) {
    const float x1 = r.x + r.width;
    const float y1 = r.y + r.height;
    p.segments.push_back({SegmentKind::move_to, {r.x, r.y}, {}, {}});
    p.segments.push_back({SegmentKind::line_to, {x1, r.y}, {}, {}});
    p.segments.push_back({SegmentKind::line_to, {x1, y1}, {}, {}});
    p.segments.push_back({SegmentKind::line_to, {r.x, y1}, {}, {}});
    p.segments.push_back({SegmentKind::close, {}, {}, {}});
}

void add_circle(path::Path& p, PointF c, float r) {
    const float k = r * kCircleKappa;
    p.segments.push_back({SegmentKind::move_to, {c.x + r, c.y}, {}, {}});
    p.segments.push_back(
        {SegmentKind::cubic_to, {c.x + r, c.y + k}, {c.x + k, c.y + r}, {c.x, c.y + r}});
    p.segments.push_back(
        {SegmentKind::cubic_to, {c.x - k, c.y + r}, {c.x - r, c.y + k}, {c.x - r, c.y}});
    p.segments.push_back(
        {SegmentKind::cubic_to, {c.x - r, c.y - k}, {c.x - k, c.y - r}, {c.x, c.y - r}});
    p.segments.push_back(
        {SegmentKind::cubic_to, {c.x + k, c.y - r}, {c.x + r, c.y - k}, {c.x + r, c.y}});
    p.segments.push_back({SegmentKind::close, {}, {}, {}});
}

path::PathShape solid(path::Rgba8 color) {
    path::PathShape shape;
    shape.paint.fill = color;
    return shape;
}

} // namespace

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
    const bool bars = spec.type == ChartType::Bar;
    const bool bubble = spec.type == ChartType::Bubble;
    const std::size_t count = spec.series.size();
    if (count == 0 || pal.series.empty()) {
        return shapes;
    }
    auto color_of = [&](std::size_t series) {
        path::Rgba8 c = pal.series[series % pal.series.size()];
        if (bubble) {
            c.a = 204;
        }
        return c;
    };
    std::vector<path::PathShape> per_series;
    per_series.reserve(count);
    for (std::size_t s = 0; s < count; ++s) {
        per_series.push_back(solid(color_of(s)));
    }
    std::vector<path::PathShape> faded; // records not fully opaque: one shape each
    for (const ChartTweenRecord& rec : records) {
        const std::size_t s = rec.key / kOptionsChartKeyStride;
        const bool visible =
            bars ? (rec.rect.width > 0.0f && rec.rect.height > 0.0f) : rec.radius > 0.0f;
        if (s >= count || !visible || !(rec.opacity > 0.0f)) {
            continue;
        }
        path::Path* target = &per_series[s].path;
        if (rec.opacity < 1.0f) {
            path::Rgba8 c = color_of(s);
            c.a = static_cast<std::uint8_t>(std::lround(static_cast<float>(c.a) * rec.opacity));
            faded.push_back(solid(c));
            target = &faded.back().path;
        }
        const float grow = kHoverGrowPx * rec.emphasis;
        if (bars) {
            add_rect(*target, {rec.rect.x - grow, rec.rect.y - grow, rec.rect.width + 2.0f * grow,
                               rec.rect.height + 2.0f * grow});
        } else {
            add_circle(*target, rec.center, rec.radius + grow);
        }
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
