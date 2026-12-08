// SPDX-License-Identifier: MIT
//
// draw_chart_text (docs/design/chart-text.md): anchors, the exact quarter turns, a free rotation
// that keeps the ink, source-over blending on transparent and opaque pixels, clipping and
// determinism, against the block-font backend.

#include "chart_text_support.hpp"
#include "tessera/ui/chart/chart_text.hpp"

#include <algorithm>
#include <cstdio>
#include <vector>

namespace {

using namespace tessera::test::chart_text;
using chart::ChartTextAnchor;
using chart::ChartTextRun;

constexpr std::uint32_t kS = 64;

BlockBackend g_backend;

struct Image {
    std::vector<std::uint8_t> px = std::vector<std::uint8_t>(kS * kS * 4, 0);
    [[nodiscard]] std::uint8_t* at(std::uint32_t x, std::uint32_t y) {
        return px.data() + (static_cast<std::size_t>(y) * kS + x) * 4U;
    }
};

struct Box {
    int x0 = 1 << 20;
    int y0 = 1 << 20;
    int x1 = -1;
    int y1 = -1; // inclusive
    long ink = 0;
};

Box ink_box(Image& img) {
    Box b;
    for (std::uint32_t y = 0; y < kS; ++y) {
        for (std::uint32_t x = 0; x < kS; ++x) {
            const std::uint8_t a = img.at(x, y)[3];
            if (a != 0) {
                b.x0 = std::min(b.x0, static_cast<int>(x));
                b.y0 = std::min(b.y0, static_cast<int>(y));
                b.x1 = std::max(b.x1, static_cast<int>(x));
                b.y1 = std::max(b.y1, static_cast<int>(y));
                b.ink += a;
            }
        }
    }
    return b;
}

ChartTextRun run(float x, float y, ChartTextAnchor anchor, float rotation = 0.0f) {
    ChartTextRun r;
    r.text = "AB"; // 12 px wide at 10 px, ascent 8, descent 2
    r.px = 10.0f;
    r.x = x;
    r.y = y;
    r.anchor = anchor;
    r.rotation = rotation;
    r.color = {200, 0, 0, 255};
    return r;
}

Box draw_one(const ChartTextRun& r) {
    Image img;
    const ChartTextRun runs[] = {r};
    chart::draw_chart_text(g_backend, runs, img.px, kS, kS);
    return ink_box(img);
}

void anchors() {
    Box b = draw_one(run(10, 20, ChartTextAnchor::Start));
    expect(b.x0 == 10 && b.x1 == 21 && b.y0 == 12 && b.y1 == 21,
           "a start anchor puts the pen origin at the anchor, ink 8 above the baseline");
    b = draw_one(run(30, 20, ChartTextAnchor::Middle));
    expect(b.x0 == 24 && b.x1 == 35, "a middle anchor centres the advance");
    b = draw_one(run(30, 20, ChartTextAnchor::End));
    expect(b.x0 == 18 && b.x1 == 29, "an end anchor ends the advance at the anchor");
    Image img;
    const ChartTextRun spaces[] = {[] {
        ChartTextRun r = run(10, 20, ChartTextAnchor::Start);
        r.text = "   ";
        return r;
    }()};
    chart::draw_chart_text(g_backend, spaces, img.px, kS, kS);
    expect(ink_box(img).ink == 0, "a run with no ink draws nothing");
}

void quarter_turns() {
    // 90 degrees: the text runs down; the glyph tops face left.
    Box b = draw_one(run(30, 20, ChartTextAnchor::Start, 90.0f));
    expect(b.x0 == 28 && b.x1 == 37 && b.y0 == 20 && b.y1 == 31,
           "a clockwise quarter turn runs the text downward, exactly");
    // -90: the text reads upward.
    b = draw_one(run(30, 20, ChartTextAnchor::Start, -90.0f));
    expect(b.x0 == 22 && b.x1 == 31 && b.y0 == 8 && b.y1 == 19,
           "a counter-clockwise quarter turn reads upward, exactly");
    // A quarter turn keeps every pixel's coverage: 12 x 10 block of 255 stays 120 px of 255.
    Image img;
    const ChartTextRun runs[] = {run(30, 20, ChartTextAnchor::Start, -90.0f)};
    chart::draw_chart_text(g_backend, runs, img.px, kS, kS);
    expect(ink_box(img).ink == 120L * 255L, "a quarter turn moves pixels without resampling");
    const Box half = draw_one(run(30, 20, ChartTextAnchor::Start, 180.0f));
    expect(half.x0 == 18 && half.x1 == 29 && half.y0 == 18 && half.y1 == 27,
           "a half turn mirrors the run about the anchor");
}

void free_rotation() {
    Image img;
    const ChartTextRun runs[] = {run(32, 32, ChartTextAnchor::Middle, -45.0f)};
    chart::draw_chart_text(g_backend, runs, img.px, kS, kS);
    const Box b = ink_box(img);
    expect(b.ink > 120L * 255L * 85 / 100 && b.ink < 120L * 255L * 115 / 100,
           "a 45 degree rotation keeps the ink area within resampling error");
    expect(b.x1 - b.x0 > 12 && b.y1 - b.y0 > 8, "the rotated box is larger than the flat one");
    expect(ink_box(img).ink == b.ink, "measuring is stable");
}

void blending() {
    Image img;
    for (std::uint32_t i = 0; i < kS * kS; ++i) {
        img.px[i * 4 + 2] = 255;
        img.px[i * 4 + 3] = 255;
    }
    ChartTextRun half = run(10, 20, ChartTextAnchor::Start);
    half.color = {255, 0, 0, 128};
    const ChartTextRun runs[] = {half};
    chart::draw_chart_text(g_backend, runs, img.px, kS, kS);
    const std::uint8_t* p = img.at(12, 15);
    expect(std::abs(p[0] - 128) <= 1 && p[1] == 0 && std::abs(p[2] - 127) <= 1 && p[3] == 255,
           "half-opaque red over opaque blue mixes the colours and stays opaque");
    expect(img.at(2, 2)[2] == 255 && img.at(2, 2)[0] == 0, "pixels outside the ink are untouched");

    Image clear;
    const ChartTextRun solid[] = {run(10, 20, ChartTextAnchor::Start)};
    chart::draw_chart_text(g_backend, solid, clear.px, kS, kS);
    const std::uint8_t* q = clear.at(12, 15);
    expect(q[0] == 200 && q[1] == 0 && q[2] == 0 && q[3] == 255,
           "ink over transparent pixels is the text colour at full alpha");
    ChartTextRun faint = run(10, 20, ChartTextAnchor::Start);
    faint.color = {200, 0, 0, 100};
    Image weak;
    const ChartTextRun faint_runs[] = {faint};
    chart::draw_chart_text(g_backend, faint_runs, weak.px, kS, kS);
    const std::uint8_t* w = weak.at(12, 15);
    expect(w[0] == 200 && w[3] == 100,
           "over transparent pixels a translucent colour keeps its alpha");
}

void clipping_and_determinism() {
    // Partly outside on every side, fully outside, a zero image: no crash and no stray writes.
    for (const float x : {-8.0f, 60.0f, 200.0f, -200.0f}) {
        for (const float y : {-4.0f, 2.0f, 70.0f}) {
            Image img;
            const ChartTextRun runs[] = {run(x, y, ChartTextAnchor::Start)};
            chart::draw_chart_text(g_backend, runs, img.px, kS, kS);
            for (const float rot : {0.0f, -90.0f, 33.0f}) {
                Image rotated;
                const ChartTextRun r[] = {run(x, y, ChartTextAnchor::Middle, rot)};
                chart::draw_chart_text(g_backend, r, rotated.px, kS, kS);
            }
        }
    }
    Image edge;
    const ChartTextRun clipped[] = {run(-6, 20, ChartTextAnchor::Start)};
    chart::draw_chart_text(g_backend, clipped, edge.px, kS, kS);
    const Box b = ink_box(edge);
    expect(b.x0 == 0 && b.x1 == 5, "a run crossing the left edge is clipped to the image");
    Image none;
    chart::draw_chart_text(g_backend, clipped, none.px, 0, 0);
    expect(ink_box(none).ink == 0, "a zero-sized image is left alone");

    Image a;
    Image c;
    const ChartTextRun several[] = {run(10, 20, ChartTextAnchor::Start),
                                    run(40, 40, ChartTextAnchor::Middle, -37.0f),
                                    run(20, 50, ChartTextAnchor::End, 90.0f)};
    chart::draw_chart_text(g_backend, several, a.px, kS, kS);
    chart::draw_chart_text(g_backend, several, c.px, kS, kS);
    expect(a.px == c.px, "drawing the same runs twice gives the same bytes");
}

} // namespace

int main() {
    anchors();
    quarter_turns();
    free_rotation();
    blending();
    clipping_and_determinism();
    if (g_failures == 0) {
        std::puts("chart_text_draw_tests: ok");
    }
    return g_failures == 0 ? 0 : 1;
}
