// SPDX-License-Identifier: MIT
//
// Hit-test and tooltip probes over the bar and scatter layouts.

#include "tessera/ui/chart/chart_layout_probe.hpp"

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
using tessera::rendering::path::PointF;
using tessera::rendering::rhi::Rect;

const std::vector<double> kValues{10.0, -5.0, 20.0, 5.0};

ChartBarLayoutInput bar_input() {
    ChartBarLayoutInput in;
    in.plot = Rect{10.0f, 20.0f, 200.0f, 100.0f};
    in.categories = 2;
    in.series = 2;
    in.values = kValues;
    in.value_min = -10.0;
    in.value_max = 20.0;
    return in;
}

void bar_probe() {
    const auto bars = layout_bars(bar_input());
    auto hit = probe_bar(bars, PointF{40.0f, 70.0f});
    expect(hit && hit->index == 0 && hit->series == 0 && hit->category == 0,
           "pointer inside c0 s0");
    expect(hit && near(hit->anchor.x, 40.0) && near(hit->anchor.y, 53.333),
           "anchor is the value-end edge");

    hit = probe_bar(bars, PointF{130.0f, 95.0f});
    expect(hit && hit->index == 2 && hit->category == 1 && hit->series == 0,
           "negative bar is hittable");

    expect(!probe_bar(bars, PointF{5.0f, 5.0f}), "a miss is nullopt");
    expect(!probe_bar(bars, PointF{40.0f, 110.0f}), "the gap above a negative-free band is a miss");
    expect(!probe_bar({}, PointF{0.0f, 0.0f}), "an empty list is a miss");

    hit = probe_bar(bars, PointF{60.0f, 80.0f}); // shared edge of c0 s0 and c0 s1
    expect(hit && hit->index == 0, "touching bars: the first in list order wins");
}

void category_probe() {
    ChartBarLayoutInput in = bar_input();
    auto c = probe_bar_category(in, PointF{150.0f, 50.0f});
    expect(c && *c == 1, "vertical: x picks the band");
    c = probe_bar_category(in, PointF{210.0f, 50.0f});
    expect(c && *c == 1, "the far edge belongs to the last band");
    c = probe_bar_category(in, PointF{10.0f, 20.0f});
    expect(c && *c == 0, "the near corner belongs to the first band");
    expect(!probe_bar_category(in, PointF{5.0f, 50.0f}), "left of the plot is a miss");
    expect(!probe_bar_category(in, PointF{50.0f, 121.0f}), "below the plot is a miss");

    in.plot = Rect{0.0f, 0.0f, 100.0f, 60.0f};
    in.orientation = ChartBarOrientation::Horizontal;
    c = probe_bar_category(in, PointF{10.0f, 40.0f});
    expect(c && *c == 1, "horizontal: y picks the band");
    in.categories = 0;
    expect(!probe_bar_category(in, PointF{10.0f, 40.0f}), "no categories is a miss");
}

void scatter_probe() {
    const std::vector<ChartScatterPoint> pts{{0.0, 0.0}, {10.0, 5.0}, {5.0, 2.5}};
    ChartScatterLayoutInput in;
    in.plot = Rect{0.0f, 0.0f, 100.0f, 50.0f};
    in.x_max = 10.0;
    in.y_max = 5.0;
    in.points = pts;
    const auto marks = layout_scatter(in);

    auto hit = probe_scatter(marks, PointF{51.0f, 26.0f});
    expect(hit && hit->index == 2 && hit->category == 2 && near(hit->anchor.x, 50.0) &&
               near(hit->anchor.y, 25.0),
           "the nearest mark, anchored at its centre");
    expect(!probe_scatter(marks, PointF{70.0f, 40.0f}), "far from every mark is a miss");
    hit = probe_scatter(marks, PointF{50.0f, 28.0f}); // 3 px from the centre, radius 3 + slack 4
    expect(hit && hit->index == 2, "slack widens the target");
    expect(!probe_scatter(marks, PointF{50.0f, 28.0f}, 4.0f, 2.0f), "max_distance bounds the hit");
    expect(!probe_scatter(marks, PointF{50.0f, 28.5f}, 0.0f), "zero slack: only inside the radius");
    expect(!probe_scatter({}, PointF{0.0f, 0.0f}), "an empty list is a miss");

    // Two bubbles at one centre: the smaller one is on top, so it wins the tie.
    const std::vector<ChartScatterMark> stacked{{PointF{10.0f, 10.0f}, 10.0f, 0},
                                                {PointF{10.0f, 10.0f}, 5.0f, 1}};
    hit = probe_scatter(stacked, PointF{12.0f, 10.0f});
    expect(hit && hit->index == 1 && hit->category == 1, "equal distance: the smaller bubble wins");
}

} // namespace

int main() {
    bar_probe();
    category_probe();
    scatter_probe();
    if (g_failures == 0) {
        std::puts("chart_layout_probe_tests: ok");
    }
    return g_failures == 0 ? 0 : 1;
}
