// SPDX-License-Identifier: MIT
//
// Grouped, stacked and horizontal bar layout (pure geometry) with negative values.

#include "tessera/ui/chart/chart_bar_layout.hpp"

#include <cmath>
#include <cstdio>
#include <vector>

namespace {

int g_failures = 0;

void expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}

bool near(double a, double b, double tol = 1e-3) {
    return std::fabs(a - b) <= tol;
}

using namespace tessera::ui::chart;
using tessera::rendering::rhi::Rect;

bool rect_is(const tessera::rendering::rhi::Rect& r, float x, float y, float w, float h) {
    return near(r.x, x) && near(r.y, y) && near(r.width, w) && near(r.height, h);
}

const std::vector<double> kMixed{10.0, -5.0, 20.0, 5.0}; // series-major: s0 = {10,-5}, s1 = {20,5}

ChartBarLayoutInput vertical_input(ChartBarMode mode) {
    ChartBarLayoutInput in;
    in.plot = Rect{10.0f, 20.0f, 200.0f, 100.0f};
    in.categories = 2;
    in.series = 2;
    in.values = kMixed;
    in.mode = mode;
    in.value_min = -10.0;
    in.value_max = 20.0;
    return in;
}

void grouped_vertical() {
    const auto bars = layout_bars(vertical_input(ChartBarMode::Grouped));
    expect(bars.size() == 4, "grouped: one rect per finite value");
    if (bars.size() != 4) {
        return;
    }
    // Category order, then series. Zero is 1/3 of the way up (-10..20 over 100 px).
    expect(rect_is(bars[0].rect, 20.0f, 53.333f, 40.0f, 33.333f),
           "c0 s0 grows up from the baseline");
    expect(near(bars[0].anchor.x, 40.0) && near(bars[0].anchor.y, 53.333),
           "anchor on the value end");
    expect(rect_is(bars[1].rect, 60.0f, 20.0f, 40.0f, 66.667f), "c0 s1 reaches the plot top");
    expect(rect_is(bars[2].rect, 120.0f, 86.667f, 40.0f, 16.667f), "c1 s0 negative hangs below");
    expect(near(bars[2].anchor.y, 103.333), "negative anchor on the lower edge");
    expect(rect_is(bars[3].rect, 160.0f, 70.0f, 40.0f, 16.667f), "c1 s1");
    expect(bars[2].series == 0 && bars[2].category == 1 && near(bars[2].value, -5.0),
           "indices and the source value are reported");
}

void grouped_gap_and_clip() {
    ChartBarLayoutInput in = vertical_input(ChartBarMode::Grouped);
    in.group_gap = 0.5f;
    const auto bars = layout_bars(in);
    expect(bars.size() == 4 && near(bars[0].rect.width, 20.0) && near(bars[0].rect.x, 30.0),
           "group_gap narrows the bar around the slot centre");

    const std::vector<double> huge{100.0};
    ChartBarLayoutInput clip;
    clip.plot = Rect{0.0f, 0.0f, 100.0f, 100.0f};
    clip.categories = 1;
    clip.series = 1;
    clip.values = huge;
    clip.value_max = 10.0;
    const auto clipped = layout_bars(clip);
    expect(clipped.size() == 1 && near(clipped[0].rect.y, 0.0) &&
               near(clipped[0].rect.height, 100.0),
           "a value beyond the domain is clipped to the plot");
}

void stacked_mixed_sign() {
    const auto bars = layout_bars(vertical_input(ChartBarMode::Stacked));
    expect(bars.size() == 4, "stacked: four segments");
    if (bars.size() != 4) {
        return;
    }
    expect(near(bars[0].rect.width, 80.0) && near(bars[0].rect.x, 20.0),
           "stack bars use the full usable band");
    expect(near(bars[0].from, 0.0) && near(bars[0].to, 10.0), "first segment from baseline");
    expect(near(bars[1].from, 10.0) && near(bars[1].to, 30.0) && near(bars[1].value, 20.0),
           "second segment starts where the first ended; to is unclipped");
    expect(rect_is(bars[1].rect, 20.0f, 20.0f, 80.0f, 33.333f),
           "the stack is clipped at the plot top");
    // c1: s0 = -5 goes down, s1 = +5 goes up; they meet at the baseline without overlap.
    expect(near(bars[2].from, 0.0) && near(bars[2].to, -5.0), "negative run is separate");
    expect(near(bars[3].from, 0.0) && near(bars[3].to, 5.0),
           "positive run restarts at the baseline");
    expect(bars[3].rect.bottom() <= bars[2].rect.y + 1e-3f, "mixed signs do not overlap");
}

void stacked_percent() {
    const std::vector<double> v{10.0, 30.0};
    ChartBarLayoutInput in;
    in.plot = Rect{0.0f, 0.0f, 100.0f, 100.0f};
    in.categories = 1;
    in.series = 2;
    in.values = v;
    in.mode = ChartBarMode::Stacked100;
    const auto bars = layout_bars(in);
    expect(bars.size() == 2, "100%: two segments");
    if (bars.size() != 2) {
        return;
    }
    expect(rect_is(bars[0].rect, 10.0f, 75.0f, 80.0f, 25.0f), "10 of 40 is a quarter");
    expect(rect_is(bars[1].rect, 10.0f, 0.0f, 80.0f, 75.0f), "30 of 40 fills the rest");
    expect(near(bars[0].value, 10.0), "value stays the source value");
}

void horizontal() {
    const std::vector<double> v{50.0, -25.0};
    ChartBarLayoutInput in;
    in.plot = Rect{0.0f, 0.0f, 100.0f, 60.0f};
    in.categories = 2;
    in.series = 1;
    in.values = v;
    in.orientation = ChartBarOrientation::Horizontal;
    in.value_min = -50.0;
    in.value_max = 50.0;
    const auto bars = layout_bars(in);
    expect(bars.size() == 2, "horizontal: two bars");
    if (bars.size() != 2) {
        return;
    }
    expect(rect_is(bars[0].rect, 50.0f, 3.0f, 50.0f, 24.0f),
           "positive bar extends right of the baseline");
    expect(near(bars[0].anchor.x, 100.0) && near(bars[0].anchor.y, 15.0),
           "anchor on the right edge");
    expect(rect_is(bars[1].rect, 25.0f, 33.0f, 25.0f, 24.0f), "negative bar extends left");
    expect(near(bars[1].anchor.x, 25.0) && near(bars[1].anchor.y, 45.0), "anchor on the left edge");
    const ChartBand band = chart_category_band(in, 1);
    expect(near(band.start, 30.0) && near(band.size, 30.0), "category bands run top to bottom");
}

void gaps_and_invalid() {
    const std::vector<double> v{std::nan(""), 5.0};
    ChartBarLayoutInput in;
    in.plot = Rect{0.0f, 0.0f, 100.0f, 100.0f};
    in.categories = 1;
    in.series = 2;
    in.values = v;
    in.value_max = 10.0;
    const auto bars = layout_bars(in);
    expect(bars.size() == 1 && bars[0].series == 1, "a NaN value is a gap");

    in.values = std::span<const double>(v.data(), 1); // shorter than series * categories
    expect(layout_bars(in).empty(), "missing values read as gaps");

    in.values = v;
    in.value_max = in.value_min;
    expect(layout_bars(in).empty(), "an empty domain yields nothing");
    in.value_max = 10.0;
    in.categories = 0;
    expect(layout_bars(in).empty(), "zero categories yields nothing");
    in.categories = 1;
    in.plot.width = 0.0f;
    expect(layout_bars(in).empty(), "an empty plot yields nothing");
}

} // namespace

int main() {
    grouped_vertical();
    grouped_gap_and_clip();
    stacked_mixed_sign();
    stacked_percent();
    horizontal();
    gaps_and_invalid();
    if (g_failures == 0) {
        std::puts("chart_bar_layout_tests: ok");
    }
    return g_failures == 0 ? 0 : 1;
}
