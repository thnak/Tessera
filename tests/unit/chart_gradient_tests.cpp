// SPDX-License-Identifier: MIT
//
// Stepped gradient bands (chart_gradient.hpp): exact tiling, pixel-snapped interior edges,
// colour ramp and bounds.

#include "chart_fill_support.hpp"
#include "tessera/ui/chart/chart_gradient.hpp"

#include <cmath>
#include <cstdio>

namespace {

using namespace tessera::ui::chart;
using namespace tessera::test::chart_fill;

std::vector<path::PointF> rect_poly(float x, float y, float w, float h) {
    return {{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}};
}

Bounds bounds(const std::vector<path::PointF>& poly) {
    Bounds b;
    for (const auto p : poly) {
        b.add(p);
    }
    return b;
}

void mixing() {
    const path::Rgba8 a{0, 100, 200, 255};
    const path::Rgba8 b{100, 200, 100, 55};
    const path::Rgba8 m = mix_rgba(a, b, 0.5f);
    expect(m.r == 50 && m.g == 150 && m.b == 150 && m.a == 155, "the midpoint of every channel");
    expect(mix_rgba(a, b, -1.0f).a == 255 && mix_rgba(a, b, 2.0f).a == 55, "t is clamped to 0..1");
}

void slab() {
    const auto poly = rect_poly(0.0f, 0.0f, 10.0f, 10.0f);
    const auto mid = clip_polygon_to_slab(poly, ChartGradientDirection::Vertical, 2.0f, 5.0f);
    expect(near(area(mid), 30.0), "a slab of height 3 over width 10");
    const Bounds b = bounds(mid);
    expect(b.y0 == 2.0f && b.y1 == 5.0f, "the cut edges are exact");
    expect(clip_polygon_to_slab(poly, ChartGradientDirection::Vertical, 20.0f, 30.0f).empty(),
           "a slab outside the polygon is empty");
    const std::vector<path::PointF> tri{{0.0f, 0.0f}, {10.0f, 0.0f}, {0.0f, 10.0f}};
    expect(
        near(area(clip_polygon_to_slab(tri, ChartGradientDirection::Horizontal, 0.0f, 5.0f)), 37.5),
        "a triangle cut by a vertical slab keeps the right area");
}

void tiling() {
    ChartGradientSpec spec;
    spec.from = {255, 0, 0, 255};
    spec.to = {0, 0, 255, 0};
    const auto poly = rect_poly(4.0f, 10.5f, 20.0f, 39.0f);
    const auto bands = gradient_bands(poly, spec);
    expect(bands.size() == 20, "one band per 2 pixels of extent (39 / 2 -> 20)");
    double total = 0.0;
    bool contiguous = true;
    bool snapped = true;
    for (std::size_t i = 0; i < bands.size(); ++i) {
        total += area(bands[i].polygon);
        const Bounds b = bounds(bands[i].polygon);
        if (i > 0) {
            contiguous = contiguous && b.y0 == bounds(bands[i - 1].polygon).y1;
            snapped = snapped && b.y0 == std::round(b.y0);
        }
        if (i + 1 < bands.size()) {
            snapped = snapped && b.y1 == std::round(b.y1);
        }
    }
    expect(near(total, 20.0 * 39.0, 1e-2), "the bands tile the polygon exactly");
    expect(contiguous && snapped, "neighbouring bands share an exact, pixel-snapped edge");
    expect(bounds(bands.front().polygon).y0 == 10.5f && bounds(bands.back().polygon).y1 == 49.5f,
           "the outer edges are the shape's own");
    const path::Rgba8 first = bands.front().color;
    const path::Rgba8 last = bands.back().color;
    expect(first.r > 240 && first.a > 240 && last.b > 240 && last.a < 15,
           "the ramp starts at the from colour and ends at the to colour");
    bool monotone = true;
    for (std::size_t i = 1; i < bands.size(); ++i) {
        monotone = monotone && bands[i].color.a <= bands[i - 1].color.a &&
                   bands[i].color.r <= bands[i - 1].color.r;
    }
    expect(monotone, "the ramp never reverses");
}

void horizontal_and_limits() {
    ChartGradientSpec spec;
    spec.direction = ChartGradientDirection::Horizontal;
    spec.from = {0, 0, 0, 255};
    spec.to = {255, 255, 255, 255};
    const auto bands = gradient_bands(rect_poly(0.0f, 0.0f, 30.0f, 5.0f), spec);
    expect(bands.size() == 15 && bounds(bands[1].polygon).x0 == 2.0f,
           "a horizontal gradient cuts along x");
    expect(bands.front().color.r < bands.back().color.r, "dark at the left, light at the right");

    const auto tall = gradient_bands(rect_poly(0.0f, 0.0f, 5.0f, 1000.0f),
                                     ChartGradientSpec{ChartGradientDirection::Vertical, {}, {}});
    expect(tall.size() == static_cast<std::size_t>(kMaxGradientBands), "the band count is bounded");
    const auto sliver = gradient_bands(rect_poly(0.0f, 0.0f, 5.0f, 0.5f),
                                       ChartGradientSpec{ChartGradientDirection::Vertical, {}, {}});
    expect(sliver.size() == 1 && near(area(sliver[0].polygon), 2.5), "a thin shape is one band");
    expect(gradient_bands({}, spec).empty() &&
               gradient_bands(rect_poly(0.0f, 0.0f, 0.0f, 5.0f), spec).empty(),
           "no polygon or no extent gives no band");
}

void concave() {
    // An L: a 30 x 30 square without its 20 x 20 upper right block, area 900 - 400 = 500.
    const std::vector<path::PointF> ell{{0, 0}, {10, 0}, {10, 20}, {30, 20}, {30, 30}, {0, 30}};
    ChartGradientSpec spec;
    spec.from = {0, 0, 0, 255};
    spec.to = {0, 0, 0, 255};
    const double want = area(ell);
    double total = 0.0;
    for (const ChartGradientBand& band : gradient_bands(ell, spec)) {
        total += area(band.polygon);
    }
    expect(near(want, 500.0) && near(total, want, 1e-2), "a concave outline keeps its area");
}

} // namespace

int main() {
    mixing();
    slab();
    tiling();
    horizontal_and_limits();
    concave();
    if (g_failures == 0) {
        std::puts("chart_gradient_tests: ok");
    }
    return g_failures == 0 ? 0 : 1;
}
