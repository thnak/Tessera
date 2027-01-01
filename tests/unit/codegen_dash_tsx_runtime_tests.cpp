// SPDX-License-Identifier: MIT
//
// A route drawn from state, end to end: `RoutePage.g.hpp` is generated at build time from TSX
// whose `<path>` binds `strokeDashoffset` to a `useState` value. The test runs it in an AppHost and
// checks what reaches the vector draw, that only the routes are damaged, and that no layout runs.

#include "RoutePage.hpp"
#include "tessera/app/host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/paint/vector_draw.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cmath>
#include <utility>
#include <vector>

namespace {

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

struct Stroke {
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
        strokes.push_back({{draw.dash.begin(), draw.dash.end()}, draw.dash_offset});
    }
    std::vector<Stroke> strokes;
};

} // namespace

int main() {
    demo::RoutePage page;
    tessera::ui::Node root(900);
    page.build(root);
    page.apply_state();

    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop(clock);
    tessera::app::HostConfig config;
    config.width = 400.0f;
    config.height = 400.0f;
    tessera::app::AppHost host(
        root, tessera::ui::style::compile_stylesheet(".fixed { stroke-dashoffset: 3px; }"), loop,
        config);

    const auto frame = [&](Sink& sink) {
        const auto result = host.begin_frame(1.0 / 60.0);
        static_cast<void>(host.paint(sink));
        host.end_frame();
        return result;
    };

    Sink first;
    frame(first);
    check(first.strokes.size() == 4, "both routes and both legs are drawn");
    if (first.strokes.size() != 4) {
        return 1;
    }
    // `pathLength={1}` over a 50 unit path: one dash unit is 50 path units.
    check(first.strokes[0].dash.size() == 1 && near(first.strokes[0].dash[0], 50.0f),
          "the literal dash array is scaled by pathLength");
    check(near(first.strokes[0].offset, 50.0f), "the first offset hides the whole route");
    check(near(first.strokes[1].offset, 3.0f), "a stylesheet offset wins over the expression");
    check(near(first.strokes[2].offset, 20.0f) && near(first.strokes[3].offset, 40.0f) &&
              near(first.strokes[3].dash[0], 20.0f),
          "each list item is scaled by its own pathLength and offset by its record");

    const std::size_t layouts = host.layout_runs();
    page.scrolled_to(0.5f);
    Sink half;
    const auto changed = frame(half);
    check(changed.frame_due && !changed.tick.needs_layout, "a new offset is a paint-only frame");
    check(host.layout_runs() == layouts, "a new offset runs no layout");
    check(!changed.render.full_redraw && !changed.render.redraw_plan.scissors.empty(),
          "a new offset damages part of the window");
    for (const auto& scissor : changed.render.redraw_plan.scissors) {
        check(scissor.width <= 120 && scissor.height <= 160, "only the routes are damaged");
    }
    check(half.strokes.size() == 4 && near(half.strokes[0].offset, 25.0f),
          "the state value reaches the stroke");
    check(half.strokes.size() == 4 && half.strokes[1].dash.size() == 2 &&
              near(half.strokes[1].dash[0], 5.0f) && near(half.strokes[1].offset, 3.0f),
          "a template dash array follows the state");

    page.scrolled_to(0.5f);
    Sink same;
    check(!frame(same).frame_due, "the same value again makes no frame");
    check(half.strokes.size() == 4 && near(half.strokes[2].offset, 30.0f),
          "list items follow the state");

    // A computed `d` is measured again: the same fraction of a route twice as long.
    tessera::ui::Node& route = *root.children()[0]->children()[0];
    tessera::ui::apply_path_data(route, "M0 0 Q50 0 100 0");
    Sink longer;
    frame(longer);
    check(!longer.strokes.empty() && near(longer.strokes[0].offset, 50.0f) &&
              near(longer.strokes[0].dash[0], 100.0f),
          "pathLength follows a new path");

    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen dash tsx runtime tests passed\n";
    return 0;
}
