// SPDX-License-Identifier: MIT
//
// Gantt drawing: shape content and order (analytic geometry of the done part, hatch, critical
// colors, milestone diamond, arrows, today line), the shape hash, and the retained raster with a
// counting fake rasterizer.

#include "gantt_test_support.hpp"
#include "tessera/ui/chart/gantt_raster.hpp"

#include <algorithm>
#include <cmath>
#include <expected>
#include <span>
#include <string_view>

namespace {

using namespace tessera::gantt_test;
using namespace tessera::ui::chart;
using tessera::rendering::path::PathShape;
using tessera::rendering::path::Rgba8;

bool same(const Rgba8& a, const Rgba8& b) {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

struct Bounds {
    float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
};

Bounds bounds_of(const PathShape& s) {
    using tessera::rendering::path::SegmentKind;
    Bounds b;
    const auto add = [&b](const tessera::rendering::path::PointF& p) {
        b.x0 = std::min(b.x0, p.x);
        b.x1 = std::max(b.x1, p.x);
        b.y0 = std::min(b.y0, p.y);
        b.y1 = std::max(b.y1, p.y);
    };
    for (const auto& seg : s.path.segments) {
        switch (seg.kind) {
        case SegmentKind::move_to:
        case SegmentKind::line_to:
            add(seg.p0);
            break;
        case SegmentKind::quad_to:
            add(seg.p0);
            add(seg.p1);
            break;
        case SegmentKind::cubic_to:
            add(seg.p0);
            add(seg.p1);
            add(seg.p2);
            break;
        case SegmentKind::close:
            break;
        }
    }
    return b;
}

std::vector<GanttTask> sample() {
    std::vector<GanttTask> t{task("a", 0, 2, 0.5f), task("b", 2, 1), task("e", 0, 2, 0.25f)};
    GanttTask m = task("m", 5, 0);
    m.milestone = true;
    t.push_back(m);
    after(t[1], "a");
    return t;
}

GanttLayout layout_of(const std::vector<GanttTask>& tasks) {
    GanttLayoutOptions o;
    o.view = ChartTimeView{day(0), 14 * kDay};
    o.width = 700.0f;
    o.now = day(8);
    return layout_gantt(tasks, o);
}

void shapes() {
    const auto tasks = sample();
    const GanttLayout layout = layout_of(tasks);
    const GanttStyle style;
    const auto shapes = gantt_shapes(layout, style);
    expect(!shapes.empty(), "a layout draws shapes");
    // Last shape: the today line at x = 400.
    const PathShape& today = shapes.back();
    expect(today.paint.stroke && same(today.paint.stroke->color, style.today) &&
               std::fabs(bounds_of(today).x0 - 400.0f) < 1e-3f,
           "the today line is drawn last at day 8");
    // The done part of a (critical, so the critical color): a solid shape from x 0 to 50.
    bool done_found = false;
    bool hatch_found = false;
    bool diamond_found = false;
    int arrow_fills = 0;
    for (const PathShape& s : shapes) {
        const Bounds b = bounds_of(s);
        if (s.paint.fill && same(*s.paint.fill, style.critical) && std::fabs(b.x0) < 1e-3f &&
            std::fabs(b.x1 - 50.0f) < 1e-3f && std::fabs((b.y1 - b.y0) - 16.0f) < 1e-3f) {
            done_found = true;
        }
        if (s.paint.stroke && s.paint.stroke->color.a == 140) {
            hatch_found = true;
        }
        if (s.paint.fill && same(*s.paint.fill, style.milestone) &&
            std::fabs((b.x1 - b.x0) - 16.0f) < 1e-3f && std::fabs((b.y1 - b.y0) - 16.0f) < 1e-3f &&
            std::fabs(b.x0 - 242.0f) < 1e-3f) {
            diamond_found = true;
        }
        if (s.paint.fill && b.x1 - b.x0 <= style.arrow_head + 1e-3f &&
            b.y1 - b.y0 <= style.arrow_head + 1e-3f && same(*s.paint.fill, style.critical)) {
            ++arrow_fills;
        }
    }
    expect(done_found, "the done half of a is a solid 50 px critical-color shape");
    expect(hatch_found, "the remaining part carries a hatch");
    expect(diamond_found, "the milestone is a 16 px diamond");
    expect(arrow_fills >= 1, "the critical arrowhead is filled in the critical color");
    GanttStyle plain = style;
    plain.hatch_remaining = false;
    const auto without = gantt_shapes(layout, plain);
    expect(without.size() < shapes.size(), "disabling the hatch removes its shapes");
    // A fully done bar has no remaining fill; an untouched one has no done part.
    std::vector<GanttTask> two{task("x", 0, 2, 1.0f), task("y", 3, 2, 0.0f)};
    const auto drawn = gantt_shapes(layout_of(two), plain);
    int solid_x = 0;
    int faint_y = 0;
    for (const PathShape& s : drawn) {
        const Bounds b = bounds_of(s);
        solid_x +=
            (s.paint.fill && s.paint.fill->a == 255 && b.x1 - b.x0 > 90.0f && b.x0 < 1.0f) ? 1 : 0;
        faint_y +=
            (s.paint.fill && s.paint.fill->a < 255 && std::fabs(b.x0 - 150.0f) < 1e-3f) ? 1 : 0;
    }
    expect(solid_x >= 1, "a finished task is one solid shape");
    expect(faint_y == 1, "an unstarted task is one faint shape");
}

void hashing() {
    const auto tasks = sample();
    const GanttStyle style;
    const auto h1 = gantt_shapes_hash(gantt_shapes(layout_of(tasks), style));
    const auto h2 = gantt_shapes_hash(gantt_shapes(layout_of(tasks), style));
    GanttStyle other = style;
    other.bar = {1, 2, 3, 255};
    auto moved = tasks;
    moved[2].end = day(3);
    expect(h1 == h2, "equal layouts hash equally");
    expect(h1 != gantt_shapes_hash(gantt_shapes(layout_of(tasks), other)) ||
               h1 != gantt_shapes_hash(gantt_shapes(layout_of(moved), style)),
           "a different style or schedule changes the hash");
    expect(h1 != gantt_shapes_hash(gantt_shapes(layout_of(moved), style)),
           "a moved bar changes the hash");
}

class CountingRasterizer final : public tessera::rendering::path::PathRasterizer {
public:
    bool fail = false;
    int calls = 0;
    std::size_t last_shapes = 0;
    [[nodiscard]] std::string_view backend_name() const noexcept override {
        return "counting";
    }
    [[nodiscard]] std::expected<tessera::rendering::path::RasterStats,
                                tessera::rendering::path::RasterError>
    rasterize(std::span<const PathShape> shapes,
              const tessera::rendering::path::RasterTarget&) override {
        ++calls;
        last_shapes = shapes.size();
        if (fail) {
            return std::unexpected(tessera::rendering::path::RasterError::backend_failure);
        }
        tessera::rendering::path::RasterStats stats;
        stats.shapes = static_cast<std::uint32_t>(shapes.size());
        return stats;
    }
};

void retained_raster() {
    CountingRasterizer rasterizer;
    GanttRaster raster(rasterizer, 700, 120);
    expect(raster.valid() && raster.pixels().size() == 700u * 120u * 4u,
           "a valid raster owns its pixels");
    const auto tasks = sample();
    const GanttLayout layout = layout_of(tasks);
    GanttStyle style;
    style.background = {10, 20, 30, 255};
    auto u = raster.update(layout, style);
    expect(u.changed && !u.failed && rasterizer.calls == 1 && rasterizer.last_shapes > 0,
           "the first update draws");
    expect(raster.pixels()[0] == 10 && raster.pixels()[1] == 20 && raster.pixels()[2] == 30 &&
               raster.pixels()[3] == 255,
           "the background is filled before the shapes");
    u = raster.update(layout, style);
    expect(!u.changed && rasterizer.calls == 1 && raster.draw_count() == 1,
           "an unchanged layout is not redrawn");
    style.bar = {0, 0, 0, 255};
    u = raster.update(layout, style);
    expect(u.changed && rasterizer.calls == 2, "a changed style redraws");
    auto moved = tasks;
    moved[0].start = day(1);
    u = raster.update(layout_of(moved), style);
    expect(u.changed && rasterizer.calls == 3, "a changed schedule redraws");
    rasterizer.fail = true;
    style.today = {0, 255, 0, 255};
    u = raster.update(layout, style);
    expect(u.failed && !u.changed, "a refused raster reports failure");
    rasterizer.fail = false;
    u = raster.update(layout, style);
    expect(u.changed && !u.failed, "the next update retries after a failure");
    GanttRaster bad(rasterizer, 0, 10);
    expect(!bad.valid() && bad.update(layout, style).failed, "a zero size is invalid");
    GanttRaster huge(rasterizer, 9000, 100);
    expect(!huge.valid(), "a raster over the width limit is invalid");
}

} // namespace

int main() {
    shapes();
    hashing();
    retained_raster();
    return tessera::time_test::finish("gantt_draw");
}
