// SPDX-License-Identifier: MIT
//
// The compiled side of the ADR-135 `<FlowFigure>` sample. Unlike codegen_flow_figure_tests (which
// only pins the generated text), this file includes the generated developer header `FlowDemo.hpp`,
// builds the real component against the scene, and runs the compiled figure through the public
// runtime it produces:
//   - build() compiles the figure once and starts its player;
//   - the figure's root is an ordinary View box whose item children are data, not scene nodes;
//   - a FlowFigureHost drives the codegen-owned player. `attach` takes the CompiledFlowFigure BY
//     VALUE (the host owns its copy), while the player is passed by reference; the host never
//     reads a clock, so the app owns the tick contract (`host.tick(dt)`);
//   - reduced motion seeks the player to the figure's poster frame (the timeline duration here).

#include "FlowDemo.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/figure/flow_figure.hpp"
#include "tessera/ui/figure/flow_figure_host.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <cmath>
#include <string_view>

namespace {

namespace ui = tessera::ui;
namespace figure = tessera::ui::figure;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

bool near(double lhs, double rhs) {
    return std::abs(lhs - rhs) <= 1e-9;
}

// Pre-order search of the scene built by the generated component.
ui::Node* find_class(ui::Node& node, std::string_view class_name) {
    if (node.class_name() == class_name) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (ui::Node* found = find_class(*child, class_name)) {
            return found;
        }
    }
    return nullptr;
}

struct Fixture {
    demo::FlowDemo page;
    ui::Node root{1000};
    ui::UpdateScheduler scheduler;

    Fixture() {
        page.build(root);
        page.mount();
        page.attach_scheduler(scheduler);
        scheduler.flush();
    }
    ~Fixture() {
        page.detach_scheduler(scheduler);
        page.unmount();
    }
};

void test_builds_figure() {
    Fixture f;
    const figure::CompiledFlowFigure& compiled = f.page.flow_figure_0();
    check(f.page.flow_figure_0_error().code == figure::FlowFigureErrorCode::None,
          "the generated figure builds without an error");
    check(compiled.nodes.size() == 2, "the figure has two nodes");
    check(compiled.edges.size() == 1, "the figure has one edge");
    check(compiled.tasks.size() == 1, "the figure has one task");
    check(compiled.tasks[0].legs.size() == 1, "two steps make one travelling leg");
    // Slice 25: the TSX smooth edge and its waypoint literal survive into the compiled spec.
    check(compiled.edges.size() == 1 &&
              compiled.edges[0].spec.route == figure::FlowRouteKind::Smooth,
          "the compiled edge takes the Smooth route");
    if (compiled.edges.size() == 1) {
        const auto& waypoints = compiled.edges[0].spec.waypoints;
        check(waypoints.size() == 3, "all three waypoints survive codegen");
        if (waypoints.size() == 3) {
            check(near(waypoints[1].x, 75.0) && near(waypoints[1].y, 10.0),
                  "the middle waypoint survives codegen");
        }
        std::size_t flat_points = 0;
        for (const auto& subpath : compiled.edges[0].flat) {
            flat_points += subpath.size();
        }
        check(flat_points > waypoints.size(), "the compiled spline flattens beyond its waypoints");
    }
    check(compiled.cues.size() == 1, "the figure has one cue");
    // Slice 14: the TSX gradient on the first node compiles into its spec.
    check(compiled.nodes[0].gradient_fill.has_value(), "the first node carries a gradient fill");
    if (compiled.nodes[0].gradient_fill) {
        const figure::FlowGradientFill& fill = *compiled.nodes[0].gradient_fill;
        check(fill.shape == figure::FlowGradientShape::Linear, "the gradient is linear");
        check(fill.stops.size() == 2, "the gradient has two stops");
        if (fill.stops.size() == 2) {
            check(near(fill.stops[0].offset, 0.0) && near(fill.stops[1].offset, 1.0),
                  "stop offsets survive codegen");
            // Codegen prints the double spelling of 128/255 as a float literal, so the stored
            // alpha is the nearest float to the quotient; compare at float precision.
            check(std::abs(static_cast<double>(fill.stops[1].color.a) - 128.0 / 255.0) < 1e-6,
                  "the alpha stop survives codegen");
        }
    }
    check(!compiled.nodes[1].gradient_fill.has_value(), "the second node has no gradient fill");
    check(near(compiled.timeline.duration(), 4.0), "the authored duration is 4.0 seconds");
    check(f.page.flow_figure_0_player().playing(),
          "the generated build() starts the figure player");
    check(near(f.page.flow_figure_0_player().timeline().time(), 0.0),
          "the player starts at time 0");
    check(near(compiled.timeline.time(), 0.0),
          "the compiled figure's own timeline is untouched by its player");
}

void test_root_is_plain_box() {
    Fixture f;
    ui::Node* fig = find_class(f.root, "fig");
    check(fig != nullptr, "the FlowFigure root box carries its class");
    if (fig == nullptr) {
        return;
    }
    // The FlowFigure root is emitted by the ordinary node path, so a plain View has no role.
    check(fig->role().empty(), "the figure box is a plain View with no role");
    check(fig->children().empty(), "FlowFigure items are data, not scene nodes");
}

void test_host_drives_compiled_figure() {
    Fixture f;
    ui::Node* fig = find_class(f.root, "fig");
    check(fig != nullptr, "the FlowFigure root box is in the built scene");
    if (fig == nullptr) {
        return;
    }
    figure::FlowFigureHost host;
    // attach copies the compiled figure; the codegen-owned player is shared by reference.
    check(host.attach(*fig, f.page.flow_figure_0(), f.page.flow_figure_0_player()),
          "the compiled figure attaches to its root box");
    check(f.page.flow_figure_0_player().playing(), "the codegen player is playing after build()");

    const figure::FlowFigureHostTick tick = host.tick(0.3);
    check(tick.advanced >= 1, "the host advances the playing figure");
    check(near(f.page.flow_figure_0_player().timeline().time(), 0.3),
          "the host's tick advances the player to 0.3 seconds");
    check(f.page.flow_figure_0_player().timeline().time() > 0.25,
          "the player has passed the task's 0.25 second start");
    check(host.animating(), "the figure is still animating mid-timeline");

    const figure::FlowFigureHostTick finish = host.tick(4.0);
    check(finish.finished >= 1, "a large tick finishes the 4.0 second timeline");
    check(!host.animating(), "the host goes quiet once the timeline ends");
    check(near(f.page.flow_figure_0_player().timeline().time(), 4.0),
          "the finished player rests at the timeline duration");

    host.detach(*fig);
    check(host.size() == 0, "detach removes the figure from the host");
}

void test_reduced_motion_poster() {
    Fixture f;
    f.page.flow_figure_0_player().set_reduced_motion(true);
    check(!f.page.flow_figure_0_player().playing(), "reduced motion pauses the player");
    const double poster = f.page.flow_figure_0_player().timeline().poster();
    check(near(poster, 4.0), "the poster frame defaults to the 4.0 second duration");
    check(near(f.page.flow_figure_0_player().timeline().time(), poster),
          "reduced motion seeks the player to the poster frame");
}

} // namespace

int main() {
    test_builds_figure();
    test_root_is_plain_box();
    test_host_drives_compiled_figure();
    test_reduced_motion_poster();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen flow figure runtime tests passed\n";
    return 0;
}
