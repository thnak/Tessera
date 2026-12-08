// SPDX-License-Identifier: MIT
//
// Scatter and bubble point layout (pure geometry).

#include "tessera/ui/chart/chart_scatter_layout.hpp"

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

ChartScatterLayoutInput base_input() {
    ChartScatterLayoutInput in;
    in.plot = Rect{0.0f, 0.0f, 100.0f, 50.0f};
    in.x_max = 10.0;
    in.y_max = 5.0;
    return in;
}

void scatter_points() {
    const double nan = std::nan("");
    const std::vector<ChartScatterPoint> pts{{0.0, 0.0}, {10.0, 5.0}, {5.0, 2.5},
                                             {nan, 1.0}, {11.0, 1.0}, {1.0, -0.5}};
    ChartScatterLayoutInput in = base_input();
    in.points = pts;
    const auto marks = layout_scatter(in);
    expect(marks.size() == 3, "non-finite and out-of-domain points are omitted");
    if (marks.size() != 3) {
        return;
    }
    expect(near(marks[0].center.x, 0.0) && near(marks[0].center.y, 50.0),
           "origin is bottom-left (y down)");
    expect(near(marks[1].center.x, 100.0) && near(marks[1].center.y, 0.0), "max is top-right");
    expect(near(marks[2].center.x, 50.0) && near(marks[2].center.y, 25.0), "midpoint");
    expect(near(marks[2].radius, 3.0) && marks[2].index == 2,
           "plain scatter uses min_radius, source index kept");
}

void plot_offset() {
    const std::vector<ChartScatterPoint> pts{{5.0, 2.5}};
    ChartScatterLayoutInput in = base_input();
    in.plot = Rect{20.0f, 10.0f, 100.0f, 50.0f};
    in.points = pts;
    const auto marks = layout_scatter(in);
    expect(marks.size() == 1 && near(marks[0].center.x, 70.0) && near(marks[0].center.y, 35.0),
           "the plot origin offsets the marks");
}

void bubbles() {
    const std::vector<ChartScatterPoint> pts{{1.0, 1.0, 1.0}, {2.0, 2.0, 5.0}, {3.0, 3.0, 9.0}};
    ChartScatterLayoutInput in = base_input();
    in.points = pts;
    auto marks = layout_scatter(in); // size domain taken from the data: 1..9
    expect(marks.size() == 3, "three bubbles");
    if (marks.size() != 3) {
        return;
    }
    expect(near(marks[0].radius, 3.0) && near(marks[2].radius, 20.0),
           "ends map to min and max radius");
    expect(near(marks[1].radius, 3.0 + 17.0 * std::sqrt(0.5)),
           "area, not radius, is linear in size");

    in.size_min = 0.0;
    in.size_max = 4.0; // explicit domain; z above it clamps
    marks = layout_scatter(in);
    expect(marks.size() == 3 && near(marks[2].radius, 20.0) &&
               near(marks[0].radius, 3.0 + 17.0 * 0.5),
           "explicit size domain and clamping");
}

void invalid() {
    ChartScatterLayoutInput in = base_input();
    const std::vector<ChartScatterPoint> pts{{1.0, 1.0}};
    in.points = pts;
    in.x_max = in.x_min;
    expect(layout_scatter(in).empty(), "an empty x domain yields nothing");
    in = base_input();
    in.points = pts;
    in.plot.height = 0.0f;
    expect(layout_scatter(in).empty(), "an empty plot yields nothing");
}

} // namespace

int main() {
    scatter_points();
    plot_offset();
    bubbles();
    invalid();
    if (g_failures == 0) {
        std::puts("chart_scatter_layout_tests: ok");
    }
    return g_failures == 0 ? 0 : 1;
}
