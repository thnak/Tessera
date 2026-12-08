// SPDX-License-Identifier: MIT
//
// Gantt layout and routing: rows and groups, exact bar, progress, milestone, summary, grid, shading
// and today geometry, the four dependency route shapes, routes that avoid bars, determinism, and a
// 5,000-task project.

#include "gantt_test_support.hpp"
#include "tessera/ui/chart/gantt_draw.hpp"
#include "tessera/ui/chart/gantt_layout.hpp"

#include <cmath>

namespace {

using namespace tessera::gantt_test;
using namespace tessera::ui::chart;
using tessera::rendering::path::PointF;
using tessera::rendering::rhi::Rect;

GanttLayoutOptions options(const GanttCalendar* calendar = nullptr) {
    GanttLayoutOptions o;
    o.view = ChartTimeView{day(0), 14 * kDay}; // 50 px per day over 700 px
    o.width = 700.0f;
    o.calendar = calendar;
    o.now = day(7);
    return o;
}

std::vector<GanttTask> sample() {
    std::vector<GanttTask> t{task("a", 0, 2, 0.5f, "Design"), task("b", 2, 1, 0.0f, "Design"),
                             task("c", 3, 3, 1.0f, "Build"), task("m", 6, 0, 0.0f, "Build"),
                             task("e", 1, 1)};
    t[3].milestone = true;
    after(t[1], "a");
    after(t[2], "b");
    after(t[3], "c");
    return t;
}

bool near(float a, float b) {
    return std::fabs(a - b) < 1e-3f;
}

bool orthogonal(const GanttRoute& r) {
    for (std::size_t i = 1; i < r.points.size(); ++i) {
        if (r.points[i].x != r.points[i - 1].x && r.points[i].y != r.points[i - 1].y) {
            return false;
        }
    }
    return r.points.size() >= 2;
}

// True when an axis-aligned segment passes through the open interior of the rectangle.
bool crosses(const PointF& a, const PointF& b, const Rect& r) {
    if (r.width <= 0.0f) {
        return false;
    }
    const float x0 = std::min(a.x, b.x);
    const float x1 = std::max(a.x, b.x);
    const float y0 = std::min(a.y, b.y);
    const float y1 = std::max(a.y, b.y);
    return x1 > r.x && x0 < r.right() && y1 > r.y && y0 < r.bottom();
}

bool avoids_other_rows(const GanttRoute& route, std::uint32_t from_row, std::uint32_t to_row,
                       const std::vector<Rect>& blocks) {
    const std::uint32_t lo = std::min(from_row, to_row);
    const std::uint32_t hi = std::max(from_row, to_row);
    for (std::uint32_t r = lo + 1; r < hi; ++r) {
        for (std::size_t i = 1; i < route.points.size(); ++i) {
            if (crosses(route.points[i - 1], route.points[i], blocks[r])) {
                return false;
            }
        }
    }
    return true;
}

void rows_and_bars() {
    const auto tasks = sample();
    const auto cal = make_gantt_calendar(0x3E, {});
    const GanttLayout l = layout_gantt(tasks, options(&cal));
    expect(l.rows.size() == 7, "two group headers and five task rows");
    expect(l.rows[0].kind == GanttRowKind::Group && l.groups[l.rows[0].group] == "Design",
           "Design header first");
    expect(l.rows[1].task == 0 && l.rows[2].task == 1 && l.rows[3].kind == GanttRowKind::Group &&
               l.rows[4].task == 2 && l.rows[5].task == 3 && l.rows[6].task == 4,
           "tasks sit under their groups; ungrouped tasks last");
    expect(near(l.content_height, 7 * 28.0f), "content height is rows times row height");
    const GanttBar& a = l.bars[0];
    expect(a.row == 1 && near(a.rect.x, 0.0f) && near(a.rect.width, 100.0f) &&
               near(a.rect.y, 34.0f) && near(a.rect.height, 16.0f),
           "bar a: two days at 50 px, centred in row 1");
    expect(near(a.progress.width, 50.0f) && near(a.progress.x, 0.0f),
           "half progress is half the bar");
    expect(near(l.bars[2].progress.width, 150.0f), "full progress fills the bar");
    expect(near(l.bars[1].progress.width, 0.0f), "no progress has no done part");
    const GanttBar& m = l.bars[3];
    expect(m.milestone && near(m.rect.x, 292.0f) && near(m.rect.width, 16.0f),
           "the milestone is a diamond box at day 6");
    expect(l.group_bars.size() == 2 && near(l.group_bars[0].rect.x, 0.0f) &&
               near(l.group_bars[0].rect.width, 150.0f) && near(l.group_bars[0].rect.y, 11.0f) &&
               near(l.group_bars[0].rect.height, 6.0f),
           "the Design summary spans a..b");
    expect(l.today_x && near(*l.today_x, 350.0f), "today at day 7");
    expect(l.grid_x.size() == 13 && near(l.grid_x.front(), 50.0f) && near(l.grid_x.back(), 650.0f),
           "day grid lines inside the plot");
    expect(l.shading.size() == 2 && near(l.shading[0].x, 250.0f) &&
               near(l.shading[0].width, 100.0f) && near(l.shading[1].x, 600.0f) &&
               near(l.shading[1].width, 100.0f) && near(l.shading[0].height, l.content_height),
           "the two weekends are shaded");
    expect(l.acyclic && l.diagnostics.empty(), "a valid project has no diagnostics");
    expect(l.bars[0].critical && l.bars[1].critical && l.bars[2].critical && l.bars[3].critical &&
               !l.bars[4].critical,
           "the chain a, b, c, m is critical; e is not");
    expect(l.bars[0].visible, "a visible bar is marked visible");
}

void narrow_cases() {
    auto tasks = sample();
    GanttLayoutOptions o = options();
    o.view = ChartTimeView{day(40), 14 * kDay};
    o.now = day(7);
    const GanttLayout l = layout_gantt(tasks, o);
    expect(!l.bars[0].visible && !l.today_x, "bars and today outside the view are hidden");
    expect(std::isfinite(l.bars[0].rect.x) && l.bars[0].rect.x < 0.0f,
           "an off-screen bar stays finite");
    for (const GanttRoute& r : l.routes) {
        expect(!r.visible, "routes outside the plot are not visible");
    }
    GanttLayoutOptions wide = options();
    const auto cal = make_gantt_calendar(0x3E, {});
    wide.calendar = &cal;
    wide.view = ChartTimeView{day(0), 1000 * kDay};
    expect(layout_gantt(tasks, wide).shading.empty(), "days narrower than 3 px are not shaded");
    tasks[0].end = tasks[0].start; // zero length
    const GanttLayout z = layout_gantt(tasks, options());
    expect(near(z.bars[0].rect.width, 2.0f), "a zero-length task keeps the minimum width");
    std::vector<GanttTask> cyc{task("x", 0, 1), task("y", 1, 1)};
    after(cyc[0], "y");
    after(cyc[1], "x");
    const GanttLayout c = layout_gantt(cyc, options());
    expect(!c.acyclic && !c.bars[0].critical && !c.critical_path.valid,
           "a cycle disables the critical path");
    bool saw = false;
    for (const auto& d : c.diagnostics) {
        saw = saw || d.code == kGanttCycle;
    }
    expect(saw, "the layout reports the cycle diagnostic");
    expect(layout_gantt({}, options()).rows.empty(), "no tasks, no rows");
}

void route_shapes() {
    const auto tasks = sample();
    const GanttLayout l = layout_gantt(tasks, options());
    expect(l.routes.size() == 3, "three dependencies, three routes");
    const GanttRoute& ab = l.routes[0];
    expect(ab.from == 0 && ab.to == 1 && ab.points.size() == 6, "a to b goes around: six points");
    expect(near(ab.points[0].x, 100) && near(ab.points[0].y, 42) && near(ab.points[1].x, 108) &&
               near(ab.points[2].y, 56) && near(ab.points[3].x, 92) && near(ab.points[5].x, 100) &&
               near(ab.points[5].y, 70),
           "the FS route leaves a's end, drops to the row boundary and enters b's start");
    expect(ab.critical && ab.arrow_dir_x == 1.0f, "critical, pointing right");
    for (const GanttRoute& r : l.routes) {
        expect(orthogonal(r), "every route is orthogonal");
    }
}

struct Fixture {
    std::vector<Rect> blocks;
    GanttRouteContext context() const {
        return GanttRouteContext{std::span<const Rect>(blocks), 0.0f, 28.0f, 8.0f, 3.0f};
    }
};

void kinds_around_a_long_bar() {
    Fixture f;
    f.blocks = {{10, 6, 80, 16}, {20, 34, 200, 16}, {120, 62, 60, 16}};
    const auto c = f.context();
    for (const GanttLinkKind k : {GanttLinkKind::FinishToStart, GanttLinkKind::StartToStart,
                                  GanttLinkKind::FinishToFinish, GanttLinkKind::StartToFinish}) {
        const GanttRoute r = gantt_route_dependency(c, 0, f.blocks[0], 2, f.blocks[2], k);
        expect(orthogonal(r), "orthogonal route");
        expect(avoids_other_rows(r, 0, 2, f.blocks),
               "the route does not cross the long bar of row 1");
        const bool enters_start =
            k == GanttLinkKind::FinishToStart || k == GanttLinkKind::StartToStart;
        expect(r.arrow_dir_x == (enters_start ? 1.0f : -1.0f),
               "arrow direction follows the entry side");
        const PointF end = r.points.back();
        expect(near(end.y, 70.0f) && near(end.x, enters_start ? 120.0f : 180.0f),
               "ends on the target anchor");
        const bool leaves_finish =
            k == GanttLinkKind::FinishToStart || k == GanttLinkKind::FinishToFinish;
        expect(near(r.points.front().x, leaves_finish ? 90.0f : 10.0f) &&
                   near(r.points.front().y, 14.0f),
               "starts on the source anchor");
    }
    const GanttRoute fs =
        gantt_route_dependency(c, 0, f.blocks[0], 2, f.blocks[2], GanttLinkKind::FinishToStart);
    expect(fs.points.size() == 6 && near(fs.points[3].x, 17.0f),
           "FS detours left of the long bar by the margin");
    const GanttRoute ff =
        gantt_route_dependency(c, 0, f.blocks[0], 2, f.blocks[2], GanttLinkKind::FinishToFinish);
    expect(near(ff.points[3].x, 223.0f), "FF detours right of the long bar");
}

void simple_routes() {
    Fixture f;
    f.blocks = {{10, 6, 80, 16}, {150, 34, 60, 16}};
    const auto c = f.context();
    const GanttRoute fs =
        gantt_route_dependency(c, 0, f.blocks[0], 1, f.blocks[1], GanttLinkKind::FinishToStart);
    expect(fs.points.size() == 4 && near(fs.points[1].x, 98.0f) && near(fs.points[2].y, 42.0f) &&
               near(fs.points[3].x, 150.0f),
           "an unobstructed FS route is out, down, in");
    Fixture same;
    same.blocks = {{10, 6, 80, 16}};
    const Rect later{150, 6, 40, 16};
    const GanttRoute flat = gantt_route_dependency(same.context(), 0, same.blocks[0], 0, later,
                                                   GanttLinkKind::FinishToStart);
    expect(flat.points.size() == 2 && near(flat.points[0].y, flat.points[1].y),
           "a same-row link is a straight line");
    // Upward link: from row 1 to row 0.
    Fixture up;
    up.blocks = {{150, 6, 60, 16}, {10, 34, 80, 16}};
    const GanttRoute r = gantt_route_dependency(up.context(), 1, up.blocks[1], 0, up.blocks[0],
                                                GanttLinkKind::FinishToStart);
    expect(orthogonal(r) && near(r.points.back().y, 14.0f) &&
               r.points.front().y > r.points.back().y,
           "an upward link ends above its start");
}

void determinism_and_scale() {
    const auto tasks = sample();
    const GanttStyle style;
    const auto a = gantt_shapes_hash(gantt_shapes(layout_gantt(tasks, options()), style));
    const auto b = gantt_shapes_hash(gantt_shapes(layout_gantt(tasks, options()), style));
    expect(a == b, "the same input gives the same shapes");

    constexpr std::uint32_t kN = 5000;
    std::vector<GanttTask> big;
    big.reserve(kN);
    for (std::uint32_t i = 0; i < kN; ++i) {
        big.push_back(task("t" + std::to_string(i), (i * 7) % 60, 1 + i % 5, 0.25f,
                           "g" + std::to_string(i / 50)));
        if (i >= 1) {
            after(big.back(), "t" + std::to_string(i - 1));
        }
        if (i >= 9 && i % 5 == 0) {
            after(big.back(), "t" + std::to_string(i - 9), GanttLinkKind::StartToStart);
        }
        if (i >= 30 && i % 11 == 0) {
            after(big.back(), "t" + std::to_string(i - 30), GanttLinkKind::FinishToFinish);
        }
    }
    GanttLayoutOptions o = options();
    o.view = ChartTimeView{day(0), 70 * kDay};
    const GanttLayout l = layout_gantt(big, o);
    expect(l.bars.size() == kN && l.rows.size() == kN + 100, "5,000 bars in 5,100 rows");
    expect(l.routes.size() > kN, "every dependency has a route");
    std::vector<Rect> blocks(l.rows.size());
    for (const GanttBar& bar : l.bars) {
        blocks[bar.row] = bar.rect;
    }
    for (const GanttGroupBar& g : l.group_bars) {
        blocks[g.row] = g.rect;
    }
    bool ok = true;
    for (const GanttRoute& r : l.routes) {
        ok = ok && orthogonal(r) &&
             avoids_other_rows(r, l.bars[r.from].row, l.bars[r.to].row, blocks);
    }
    expect(ok, "all 5,000-task routes are orthogonal and avoid the bars of other rows");
    const GanttLayout again = layout_gantt(big, o);
    expect(gantt_shapes_hash(gantt_shapes(l, GanttStyle{})) ==
               gantt_shapes_hash(gantt_shapes(again, GanttStyle{})),
           "the large layout is deterministic");
}

} // namespace

int main() {
    rows_and_bars();
    narrow_cases();
    route_shapes();
    kinds_around_a_long_bar();
    simple_routes();
    determinism_and_scale();
    return tessera::time_test::finish("gantt_layout");
}
