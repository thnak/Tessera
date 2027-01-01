// SPDX-License-Identifier: MIT
//
// Shapes mapped from state inside an inline `<svg>` (codegen_base/svg_map/App.tsx), end to end: the
// generated page runs in an AppHost and the test checks what reaches the vector draw, in paint
// order, as the list changes.

#include "App.hpp"
#include "tessera/app/host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/paint/vector_draw.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cmath>
#include <vector>

namespace {

using demo::gen::Leg;

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

bool near(float a, float b) {
    return std::abs(a - b) < 0.01f;
}

struct Draw {
    tessera::rendering::rhi::Rect rect;
    std::vector<tessera::rendering::path::PathSegment> segments; // empty: the literal geometry
    std::vector<float> dash;
    float offset = 0.0f;
};

class Sink final : public tessera::ui::paint::PaintSink {
public:
    void fill_rect(const tessera::rendering::rhi::Rect&,
                   const tessera::rendering::rhi::Color&) override {}
    void fill_rounded_rect(const tessera::rendering::rhi::Rect&,
                           const tessera::rendering::rhi::Color&, float) override {}
    void draw_text(const tessera::ui::paint::TextDraw&) override {}
    void draw_vector(const tessera::ui::paint::VectorDraw& draw) override {
        draws.push_back({draw.rect,
                         {draw.segments.begin(), draw.segments.end()},
                         {draw.dash.begin(), draw.dash.end()},
                         draw.dash_offset});
    }
    std::vector<Draw> draws;
};

// A computed line from (x0, y) to (x1, y).
bool line(const Draw& draw, float x0, float x1) {
    return draw.segments.size() == 2 && near(draw.segments[0].p0.x, x0) &&
           near(draw.segments[1].p0.x, x1);
}

// A computed circle moves to its centre, then to its leftmost point, and draws four cubics.
bool circle(const Draw& draw, float cx) {
    return draw.segments.size() >= 6 && near(draw.segments[0].p0.x, cx) &&
           near(draw.segments[1].p0.x, cx - 5.0f) && near(draw.segments[1].p0.y, 50.0f) &&
           near(draw.segments[2].p2.x, cx) && near(draw.segments[2].p2.y, 45.0f);
}

} // namespace

int main() {
    demo::App page;
    tessera::ui::Node root(900);
    page.build(root);
    page.apply_state();

    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop(clock);
    tessera::app::HostConfig config;
    config.width = 400.0f;
    config.height = 400.0f;
    tessera::app::AppHost host(root, tessera::ui::style::compile_stylesheet(""), loop, config);

    const auto frame = [&](Sink& sink) {
        static_cast<void>(host.begin_frame(1.0 / 60.0));
        static_cast<void>(host.paint(sink));
        host.end_frame();
    };

    Sink first;
    frame(first);
    check(first.draws.size() == 6, "two static paths, two mapped paths and two mapped circles");
    if (first.draws.size() != 6) {
        return 1;
    }
    for (const Draw& draw : first.draws) {
        check(near(draw.rect.x, first.draws[0].rect.x) &&
                  near(draw.rect.y, first.draws[0].rect.y) && near(draw.rect.width, 100.0f) &&
                  near(draw.rect.height, 100.0f),
              "every layer fills the svg box, so all share its viewBox");
    }
    check(first.draws[0].segments.empty() && first.draws[5].segments.empty(),
          "the static paths stay first and last in paint order");
    check(line(first.draws[1], 0.0f, 20.0f) && line(first.draws[2], 40.0f, 90.0f),
          "each item draws its own path, in list order");
    check(first.draws[1].dash.size() == 1 && near(first.draws[1].dash[0], 20.0f) &&
              near(first.draws[1].offset, 15.0f) && near(first.draws[2].dash[0], 50.0f) &&
              near(first.draws[2].offset, 25.0f),
          "each item has its own strokeDashoffset in pathLength units");
    check(circle(first.draws[3], 30.0f) && circle(first.draws[4], 60.0f),
          "mapped circles follow the paths, at their own centres");

    // Reorder, change one offset, move a circle, and turn the conditional shape on.
    page.show({Leg{2, "M40 10 L90 10", 1.0f, 70.0f}, Leg{1, "M0 10 L20 10", 0.25f, 30.0f}}, true);
    Sink second;
    frame(second);
    check(second.draws.size() == 7, "the conditional path is drawn");
    if (second.draws.size() == 7) {
        check(line(second.draws[1], 40.0f, 90.0f) && near(second.draws[1].offset, 0.0f) &&
                  line(second.draws[2], 0.0f, 20.0f),
              "items follow their keys");
        check(circle(second.draws[3], 70.0f) && circle(second.draws[4], 30.0f),
              "a computed circle follows state");
        check(second.draws[5].segments.empty() && second.draws[6].segments.empty(),
              "the conditional path paints before the last static one");
    }

    page.show({}, false);
    Sink empty;
    frame(empty);
    check(empty.draws.size() == 2, "an empty list leaves the static paths");

    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen svg map runtime tests passed\n";
    return 0;
}
