// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_gradient.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace tessera::ui::chart {
namespace {

using path::PointF;

float coord(PointF p, ChartGradientDirection axis) noexcept {
    return axis == ChartGradientDirection::Vertical ? p.y : p.x;
}

PointF cut(PointF a, PointF b, ChartGradientDirection axis, float at) noexcept {
    const float ca = coord(a, axis);
    const float cb = coord(b, axis);
    const float t = (at - ca) / (cb - ca);
    PointF p{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
    (axis == ChartGradientDirection::Vertical ? p.y : p.x) = at; // exact on the edge
    return p;
}

// Keeps the side of 'at' selected by 'keep_above' (coordinate >= at) or below.
std::vector<PointF> half(std::span<const PointF> in, ChartGradientDirection axis, float at,
                         bool keep_above) {
    std::vector<PointF> out;
    auto inside = [&](PointF p) {
        return keep_above ? coord(p, axis) >= at : coord(p, axis) <= at;
    };
    for (std::size_t i = 0; i < in.size(); ++i) {
        const PointF cur = in[i];
        const PointF prev = in[(i + in.size() - 1) % in.size()];
        const bool cur_in = inside(cur);
        if (cur_in != inside(prev)) {
            out.push_back(cut(prev, cur, axis, at));
        }
        if (cur_in) {
            out.push_back(cur);
        }
    }
    return out;
}

} // namespace

path::Rgba8 mix_rgba(path::Rgba8 a, path::Rgba8 b, float t) noexcept {
    t = std::clamp(t, 0.0f, 1.0f);
    auto lerp = [t](std::uint8_t x, std::uint8_t y) {
        return static_cast<std::uint8_t>(std::lround(
            static_cast<float>(x) + (static_cast<float>(y) - static_cast<float>(x)) * t));
    };
    return {lerp(a.r, b.r), lerp(a.g, b.g), lerp(a.b, b.b), lerp(a.a, b.a)};
}

std::vector<PointF> clip_polygon_to_slab(std::span<const PointF> polygon,
                                         ChartGradientDirection axis, float lo, float hi) {
    if (polygon.size() < 3 || !(lo <= hi)) {
        return {};
    }
    std::vector<PointF> above = half(polygon, axis, lo, true);
    if (above.size() < 3) {
        return {};
    }
    std::vector<PointF> out = half(above, axis, hi, false);
    return out.size() < 3 ? std::vector<PointF>{} : out;
}

std::vector<ChartGradientBand> gradient_bands(std::span<const PointF> polygon,
                                              const ChartGradientSpec& spec) {
    std::vector<ChartGradientBand> bands;
    if (polygon.size() < 3) {
        return bands;
    }
    float lo = coord(polygon[0], spec.direction);
    float hi = lo;
    for (const PointF& p : polygon) {
        lo = std::min(lo, coord(p, spec.direction));
        hi = std::max(hi, coord(p, spec.direction));
    }
    const float extent = hi - lo;
    if (!(extent > 0.0f) || !std::isfinite(extent)) {
        return bands;
    }
    const int count =
        std::clamp(static_cast<int>(std::ceil(extent / kMinGradientBandPx)), 1, kMaxGradientBands);
    float edge = lo;
    for (int i = 0; i < count; ++i) {
        float next = hi;
        if (i + 1 < count) {
            next = std::round(lo + extent * static_cast<float>(i + 1) / static_cast<float>(count));
            next = std::clamp(next, edge, hi);
        }
        if (next > edge) {
            ChartGradientBand band;
            band.polygon = clip_polygon_to_slab(polygon, spec.direction, edge, next);
            // Colour at the middle of the band's share of the extent, not of its snapped width.
            band.color = mix_rgba(spec.from, spec.to,
                                  (static_cast<float>(i) + 0.5f) / static_cast<float>(count));
            if (!band.polygon.empty()) {
                bands.push_back(std::move(band));
            }
        }
        edge = next;
    }
    return bands;
}

} // namespace tessera::ui::chart
