// SPDX-License-Identifier: MIT
//
// Bar fills and marks of the options chart: options.fill (solid, gradient bands, pattern), the bar
// corner radius and the marker glyph. See options_chart_internal.hpp.

#include "options_chart_internal.hpp"
#include "tessera/ui/chart/options_chart_animation.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <map>
#include <utility>

namespace tessera::ui::chart::detail {
namespace {

using path::PointF;

struct BarInfo {
    bool positive = true; // the value end is up (vertical) or right (horizontal)
    bool rounded = true;  // this segment takes the corner radius
};

// Per source bar: its direction and whether the stacked rule rounds it. In a stack with "last" only
// the outermost segment of each sign side is rounded; a grouped bar is always its own end.
std::map<std::size_t, BarInfo> bar_infos(const ChartSpec& spec, const OptionsChartScene& scene) {
    std::map<std::size_t, BarInfo> infos;
    std::map<std::pair<std::size_t, bool>, std::size_t> outermost; // (category, sign) -> bar index
    for (std::size_t i = 0; i < scene.bars.size(); ++i) {
        const ChartBarRect& bar = scene.bars[i];
        const bool positive = bar.value >= 0.0;
        infos[options_chart_key(bar.series, bar.category)] = {positive, true};
        const auto key = std::make_pair(bar.category, positive);
        const auto found = outermost.find(key);
        if (found == outermost.end() ||
            std::fabs(bar.to) > std::fabs(scene.bars[found->second].to)) {
            outermost[key] = i;
        }
    }
    const bool last_only = spec.options.bar.stacked &&
                           spec.options.bar.border_radius_stacked == ChartBarRadiusStacked::Last;
    if (last_only) {
        for (auto& [key, info] : infos) {
            info.rounded = false;
        }
        for (const auto& [at, index] : outermost) {
            const ChartBarRect& bar = scene.bars[index];
            infos[options_chart_key(bar.series, bar.category)].rounded = true;
        }
    }
    return infos;
}

void append_polygon(path::Path& p, const std::vector<PointF>& points) {
    bool first = true;
    for (const PointF& pt : points) {
        p.segments.push_back(
            {first ? path::SegmentKind::move_to : path::SegmentKind::line_to, pt, {}, {}});
        first = false;
    }
    p.segments.push_back({path::SegmentKind::close, {}, {}, {}});
}

} // namespace

path::PathShape solid(path::Rgba8 color) {
    path::PathShape shape;
    shape.paint.fill = color;
    return shape;
}

path::Rgba8 with_opacity(path::Rgba8 color, float factor) noexcept {
    const float f = std::clamp(factor, 0.0f, 1.0f);
    color.a = static_cast<std::uint8_t>(std::lround(static_cast<float>(color.a) * f));
    return color;
}

path::Rgba8 mark_color(const ChartSpec& spec, const OptionsChartPalette& pal, std::size_t series) {
    path::Rgba8 color = pal.series[series % pal.series.size()];
    if (spec.options.fill.opacity.has_value()) {
        return with_opacity(color, *spec.options.fill.opacity);
    }
    if (spec.type == ChartType::Bubble) {
        color.a = 204;
    }
    return color;
}

void append_mark(path::Path& out, const ChartSpec& spec, PointF center, float radius) {
    append_marker(out, spec.options.markers.shape, center, radius);
}

std::vector<path::PathShape> make_bar_shapes(const ChartSpec& spec, const OptionsChartPalette& pal,
                                             const OptionsChartScene& scene,
                                             std::span<const BarDraw> draws) {
    const ChartOptions& o = spec.options;
    const std::size_t count = spec.series.size();
    std::vector<path::PathShape> out;
    if (count == 0 || pal.series.empty()) {
        return out;
    }
    const std::map<std::size_t, BarInfo> infos = bar_infos(spec, scene);
    const float fill_opacity = o.fill.opacity.value_or(1.0f);
    const PointF origin{scene.plot.x, scene.plot.y};
    std::vector<path::PathShape> merged; // opaque solid bars, one shape per series
    merged.reserve(count);
    for (std::size_t s = 0; s < count; ++s) {
        merged.push_back(solid(with_opacity(pal.series[s % pal.series.size()], fill_opacity)));
    }
    std::vector<path::PathShape> extra; // everything else, in bar order
    for (const BarDraw& draw : draws) {
        const rendering::rhi::Rect& r = draw.rect;
        if (draw.series >= count || !(draw.opacity > 0.0f) || !(r.width > 0.0f) ||
            !(r.height > 0.0f)) {
            continue;
        }
        const auto found = infos.find(options_chart_key(draw.series, draw.category));
        const BarInfo info = found != infos.end() ? found->second : BarInfo{};
        const ChartCornerRadii radii =
            bar_corner_radii(r, scene.horizontal, info.positive, o.bar.border_radius,
                             o.bar.border_radius_application, info.rounded);
        const path::Rgba8 base =
            draw.has_color
                ? draw.color
                : chart_apply_tint(pal.series[draw.series % pal.series.size()], draw.tint);
        const float eff = fill_opacity * draw.opacity;
        switch (o.fill.type) {
        case ChartFillType::Solid:
            if (draw.opacity >= 1.0f && draw.tint == 0.0f && !draw.has_color) {
                append_rounded_rect(merged[draw.series].path, r, radii);
            } else {
                extra.push_back(solid(with_opacity(base, eff)));
                append_rounded_rect(extra.back().path, r, radii);
            }
            break;
        case ChartFillType::Gradient: {
            ChartGradientSpec g;
            g.direction = o.fill.gradient.direction;
            g.from = with_opacity(base, o.fill.gradient.opacity_from * eff);
            g.to = with_opacity(o.fill.gradient.to_color.value_or(base),
                                o.fill.gradient.opacity_to * eff);
            for (ChartGradientBand& band : gradient_bands(rounded_rect_polygon(r, radii), g)) {
                extra.push_back(solid(band.color));
                append_polygon(extra.back().path, band.polygon);
            }
            break;
        }
        case ChartFillType::Pattern: {
            extra.push_back(solid(with_opacity(base, o.fill.pattern_background * eff)));
            append_rounded_rect(extra.back().path, r, radii);
            const ChartHatch hatch =
                radii.any() ? hatch_convex(rounded_rect_polygon(r, radii), o.fill.pattern, origin)
                            : hatch_rect(r, o.fill.pattern, origin);
            for (path::PathShape& shape : hatch_shapes(hatch, with_opacity(base, eff))) {
                extra.push_back(std::move(shape));
            }
            break;
        }
        }
    }
    for (path::PathShape& shape : merged) {
        if (!shape.path.segments.empty()) {
            out.push_back(std::move(shape));
        }
    }
    std::ranges::move(extra, std::back_inserter(out));
    return out;
}

} // namespace tessera::ui::chart::detail
