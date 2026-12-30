// SPDX-License-Identifier: MIT
//
// FlowFigureHost (ADR-135 sample slice): a compiled FlowFigure hosted as in-pass node
// content. The host syncs visibility from node.rendered(), holds hidden figures, applies
// the reduced-motion poster through the player, damages only when the whole sampled
// frame changed, and goes quiet once the animation settles.

#include "chart_line_support.hpp"
#include "paint_cache_test_support.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/ui/chart/chart_surface.hpp"
#include "tessera/ui/figure/flow_figure.hpp"
#include "tessera/ui/figure/flow_figure_host.hpp"

#include <cmath>
#include <memory>

namespace {

using namespace paint_cache_test;
using tessera::test::chart_line::ColumnRasterizer;
using tessera::ui::has_flag;
using tessera::ui::animation::TimelinePlayer;
using tessera::ui::figure::CompiledFlowFigure;
using tessera::ui::figure::FlowFigureBuilder;
using tessera::ui::figure::FlowFigureHost;
using tessera::ui::figure::FlowFigureSpec;

namespace chart = tessera::ui::chart;
namespace rhi = tessera::rendering::rhi;

using tessera::ui::figure::FlowEdgeSpec;
using tessera::ui::figure::FlowNodeSpec;
using tessera::ui::figure::FlowStepSpec;
using tessera::ui::figure::FlowTaskSpec;
using tessera::ui::figure::kNoFlowNode;

// A small two-node figure: one edge, one travelling task, one cue. Times are derived:
// task departs at 0.2 (first hold) and arrives after length/120 seconds.
CompiledFlowFigure make_figure() {
    FlowFigureBuilder builder;
    builder.set_hold(0.3);
    FlowNodeSpec node_a;
    node_a.box = {10, 30, 60, 30};
    node_a.label = "In";
    const auto a = builder.add_node(node_a);
    FlowNodeSpec node_b;
    node_b.box = {140, 30, 60, 30};
    node_b.label = "Out";
    const auto b = builder.add_node(node_b);
    builder.add_edge(FlowEdgeSpec{.id = 0,
                                  .from = a,
                                  .to = b,
                                  .route = tessera::ui::figure::FlowRouteKind::Orthogonal,
                                  .waypoints = {},
                                  .color = {},
                                  .width = 0.0F,
                                  .reveal = {0.0, 0.0},
                                  .reveal_easing = {}});
    builder.add_task(
        FlowTaskSpec{0,
                     "job",
                     {FlowStepSpec{a, 0.2, 0.0, 0, {}}, FlowStepSpec{b, 0.3, 0.0, 0, {}}},
                     0.0,
                     {},
                     0.0F});
    auto built = builder.build();
    if (!built) {
        // Defensive only: the fixture above is valid. Return a one-node figure rather than
        // default-constructing one (Timeline's constructor is explicit).
        FlowFigureBuilder fallback;
        FlowNodeSpec only;
        only.box = {0, 0, 10, 10};
        (void)fallback.add_node(only);
        auto minimal = fallback.build();
        return std::move(*minimal);
    }
    return std::move(*built);
}

struct Scene {
    Node root{1};
    Node* figure_node = nullptr;
    CountingStyles styles;
    TimelinePlayer player;
    FlowFigureHost host;

    Scene() {
        root.set_bounds({0, 0, 220, 100});
        figure_node = &root.add_child(std::make_unique<Node>(2));
        figure_node->set_bounds({0, 0, 210, 90});
        styles.set(1, styled({{"background-color", "#101010"}}));
        styles.set(2, styled({{"background-color", "#202020"}}));

        CompiledFlowFigure figure = make_figure();
        player = TimelinePlayer(figure.timeline);
        (void)host.attach(*figure_node, std::move(figure), player);
    }

    void settle() {
        clear_all(root);
    }
};

bool near(double lhs, double rhs) {
    return std::abs(lhs - rhs) <= 1e-9;
}

bool attach_detach_and_settled_idle() {
    Scene scene;
    bool ok = expect(scene.host.size() == 1, "one figure attached");
    ok = expect(has_flag(scene.figure_node->dirty(), tessera::ui::Dirty::Paint),
                "attach damages the node") &&
         ok;

    // Not playing yet: ticks advance nothing and damage nothing.
    scene.settle();
    auto tick = scene.host.tick(0.25);
    ok = expect(tick.advanced == 0 && tick.damaged == 0 && !scene.host.animating(),
                "a non-playing figure is idle") &&
         ok;

    // Play to the end in small steps, then the host must go quiet.
    scene.player.play();
    for (int i = 0; i < 40 && tick.finished == 0; ++i) {
        tick = scene.host.tick(0.25);
    }
    ok = expect(tick.finished == 1, "the figure finishes") && ok;
    scene.settle();
    tick = scene.host.tick(0.25);
    ok = expect(tick.advanced == 0 && tick.damaged == 0 && !scene.host.animating(),
                "a settled figure damages nothing and wakes nothing") &&
         ok;

    scene.host.detach(*scene.figure_node);
    ok = expect(scene.host.size() == 0 &&
                    has_flag(scene.figure_node->dirty(), tessera::ui::Dirty::Paint),
                "detach damages so the area repaints") &&
         ok;
    scene.host.detach(*scene.figure_node);
    ok = expect(scene.host.size() == 0, "a second detach is a no-op") && ok;
    return ok;
}

bool whole_frame_damage_during_cue() {
    // A cue-only figure: no tasks, just a fading caption. The dot-based damage test of
    // MotionFigureHost would miss this; the whole-frame fingerprint must catch it.
    FlowFigureSpec spec;
    spec.hold = 0.0;
    FlowNodeSpec cue_node;
    cue_node.id = 1;
    cue_node.box = {10, 30, 60, 30};
    cue_node.label = "In";
    spec.nodes.push_back(std::move(cue_node));
    spec.cues.push_back(tessera::ui::figure::FlowCueSpec{
        0, 1, {}, tessera::ui::figure::FlowCuePlacement::Above, {0.0, 1.0}, 0.5, 0.5, "Wait"});
    auto built = tessera::ui::figure::build_flow_figure(spec);
    bool ok = expect(built.has_value(), "cue-only figure builds");
    if (!built) {
        return false;
    }

    Scene scene;
    // Replace the scene's figure with the cue-only one on a fresh host/player pair.
    scene.host.detach(*scene.figure_node);
    TimelinePlayer player(built->timeline);
    ok = expect(scene.host.attach(*scene.figure_node, std::move(*built), player),
                "cue figure attaches") &&
         ok;
    scene.settle();
    player.play();
    const auto tick = scene.host.tick(0.25); // inside cue fade-in
    ok = expect(tick.advanced == 1 && tick.damaged == 1, "a cue fade alone damages the node") && ok;
    return ok;
}

bool hidden_and_reduced_motion() {
    Scene scene;
    scene.player.play();
    scene.figure_node->set_visible(false);
    scene.settle();
    auto tick = scene.host.tick(0.5);
    bool ok = expect(tick.advanced == 0 && tick.damaged == 0, "a hidden figure holds time");
    ok = expect(near(scene.player.timeline().time(), 0.0), "hidden time is held") && ok;

    scene.figure_node->set_visible(true);
    tick = scene.host.tick(0.5);
    ok = expect(tick.advanced == 1 && near(scene.player.timeline().time(), 0.5),
                "showing resumes from the held time") &&
         ok;

    // Reduced motion: poster frame (end of this figure) and paused.
    scene.player.set_reduced_motion(true);
    ok = expect(!scene.player.playing() && !scene.host.animating(),
                "reduced motion pauses the figure") &&
         ok;
    return ok;
}

// Parking hides a node's descendants without flagging them, so the host asks the ancestors.
bool parked_ancestor_holds_time() {
    Scene scene;
    scene.player.play();
    scene.root.park();
    scene.settle();
    bool ok = expect(!scene.host.animating(), "a figure under a parked node reports no animation");
    const auto tick = scene.host.tick(0.5);
    ok = expect(tick.advanced == 0 && tick.damaged == 0, "a parked figure holds time") && ok;
    return ok;
}

bool chart_slot_paints_textures() {
    // Chart slot (ADR-135 slice 12): a borrowed ChartSurface attached to a figure node paints
    // its texture quads into that node's box, under the border and label. Unknown figure nodes
    // refuse, re-attach replaces, and detach stops the texture.
    auto device = tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    ColumnRasterizer fake;
    chart::LineChartConfig config;
    config.width = 64;
    config.height = 32;
    config.pixels_per_second = 8.0;
    auto surface = chart::ChartSurface::make_line(*device, fake, config, 4096, "cpu");
    std::uint64_t index = 0;
    tessera::test::chart_line::feed(surface->series(), index, 32, 0.0625);
    (void)surface->update();

    Scene scene;
    // The fixture's first node ("In") is builder id 1; 99 does not exist.
    bool ok = expect(scene.host.attach_chart(*scene.figure_node, 1, *surface),
                     "a chart attaches to a figure node");
    ok = expect(scene.host.has_chart(*scene.figure_node, 1), "the chart is recorded") && ok;
    ok = expect(!scene.host.attach_chart(*scene.figure_node, 99, *surface),
                "an unknown figure node refuses the chart") &&
         ok;
    ok = expect(has_flag(scene.figure_node->dirty(), tessera::ui::Dirty::Paint),
                "attaching damages the node") &&
         ok;

    scene.settle();
    RecordingSink sink;
    scene.host.paint_node_content(*scene.figure_node, {0, 0, 210, 90}, 1.0F, sink);
    std::size_t textures = 0;
    for (const auto& call : sink.calls) {
        if (call.kind == Call::Kind::Texture) {
            ++textures;
        }
    }
    ok = expect(textures == 1, "the chart node paints one texture quad") && ok;

    ok = expect(scene.host.detach_chart(*scene.figure_node, 1), "the chart detaches") && ok;
    ok = expect(!scene.host.has_chart(*scene.figure_node, 1), "the chart is gone") && ok;
    sink.calls.clear();
    scene.host.paint_node_content(*scene.figure_node, {0, 0, 210, 90}, 1.0F, sink);
    textures = 0;
    for (const auto& call : sink.calls) {
        if (call.kind == Call::Kind::Texture) {
            ++textures;
        }
    }
    ok = expect(textures == 0, "a detached chart paints no texture") && ok;
    return ok;
}

bool contain_fit_scales_paint() {
    // Scale-to-fit (ADR-135 slice 15): set_fit switches the entry's paint mapping. The figure
    // is 210x90 with one node at {10,30,60,30}; painted into a doubled box under Contain the
    // node fill must land at the doubled rect.
    FlowFigureSpec spec;
    spec.size = {210, 90};
    FlowNodeSpec node_spec;
    node_spec.id = 1;
    node_spec.box = {10, 30, 60, 30};
    node_spec.label = "In";
    spec.nodes.push_back(node_spec);
    auto built = tessera::ui::figure::build_flow_figure(spec);
    bool ok = expect(built.has_value(), "sized figure builds");
    if (!built) {
        return false;
    }

    Scene scene;
    scene.host.detach(*scene.figure_node);
    TimelinePlayer player(built->timeline);
    ok = expect(scene.host.attach(*scene.figure_node, std::move(*built), player),
                "sized figure attaches") &&
         ok;
    ok = expect(scene.host.set_fit(*scene.figure_node, tessera::ui::figure::FlowFigureFit::Contain),
                "set_fit applies to an attached node") &&
         ok;

    RecordingSink sink;
    scene.host.paint_node_content(*scene.figure_node, {0, 0, 420, 180}, 1.0F, sink);
    bool saw_doubled = false;
    for (const auto& call : sink.calls) {
        if (call.kind == Call::Kind::Rounded && call.rect.x == 20 && call.rect.y == 60 &&
            call.rect.width == 120 && call.rect.height == 60) {
            saw_doubled = true;
        }
    }
    ok = expect(saw_doubled, "Contain doubles the node fill in a doubled box") && ok;

    tessera::ui::Node stranger{77};
    ok = expect(!scene.host.set_fit(stranger, tessera::ui::figure::FlowFigureFit::Contain),
                "set_fit on an unattached node is false") &&
         ok;
    return ok;
}

bool hit_testing_and_click_seek() {
    // ADR-135 slice 19: world points resolve through the same fit transform the painter used.
    // The Scene fixture's figure is 210x90 in a (0,0,210,90) node: "In" spans x 10..70 and
    // "Out" x 140..200 at y 30..60, both at 1:1 under the default fit.
    Scene scene;
    bool ok = expect(scene.host.node_at(*scene.figure_node, {20, 40}) == 1,
                     "a point in the first node hits it");
    ok = expect(scene.host.node_at(*scene.figure_node, {150, 40}) == 2,
                "a point in the second node hits it") &&
         ok;
    ok = expect(scene.host.node_at(*scene.figure_node, {100, 10}) ==
                    tessera::ui::figure::kNoFlowNode,
                "a point between nodes misses") &&
         ok;

    // Clicking "Out" seeks to the leg arrival (0.2 hold + 70px at the 120px/s task speed).
    scene.settle();
    ok = expect(scene.host.click(*scene.figure_node, {150, 40}), "clicking a node seeks") && ok;
    ok = expect(near(scene.player.timeline().time(), 0.2 + 70.0 / 120.0),
                "the seek lands on the arrival at the clicked node") &&
         ok;
    ok = expect(has_flag(scene.figure_node->dirty(), tessera::ui::Dirty::Paint),
                "the click damages the node") &&
         ok;
    ok = expect(scene.host.click(*scene.figure_node, {20, 40}), "clicking the first node seeks") &&
         ok;
    ok = expect(near(scene.player.timeline().time(), 0.0),
                "the first node's rest is the task begin") &&
         ok;
    ok = expect(!scene.host.click(*scene.figure_node, {100, 10}), "a miss does not seek") && ok;

    // Under Contain in a doubled world box, hit testing maps through the 2x view. Uses a sized
    // figure (the shared fixture has no intrinsic size, so Contain has nothing to scale).
    FlowFigureSpec sized;
    sized.size = {210, 90};
    FlowNodeSpec first;
    first.id = 1;
    first.box = {10, 30, 60, 30};
    sized.nodes.push_back(first);
    FlowNodeSpec second;
    second.id = 2;
    second.box = {140, 30, 60, 30};
    sized.nodes.push_back(second);
    auto sized_built = tessera::ui::figure::build_flow_figure(sized);
    ok = expect(sized_built.has_value(), "the sized figure builds") && ok;
    if (!sized_built) {
        return ok;
    }
    Scene sized_scene;
    sized_scene.host.detach(*sized_scene.figure_node);
    TimelinePlayer sized_player(sized_built->timeline);
    ok = expect(sized_scene.host.attach(*sized_scene.figure_node, std::move(*sized_built),
                                        sized_player),
                "the sized figure attaches") &&
         ok;
    sized_scene.figure_node->set_bounds({0, 0, 420, 180});
    ok = expect(sized_scene.host.set_fit(*sized_scene.figure_node,
                                         tessera::ui::figure::FlowFigureFit::Contain),
                "contain applies") &&
         ok;
    ok = expect(sized_scene.host.node_at(*sized_scene.figure_node, {300, 80}) == 2,
                "contain maps the doubled point back to the second node") &&
         ok;
    return ok;
}

bool drag_scrubs_the_timeline() {
    // ADR-135 slice 20: drag_to seeks proportionally across the figure width. The fixture sets
    // no size, so the builder derives it from the node boxes: the rightmost node ends at 200,
    // making 200 the scrub axis (not the 210-wide slot).
    Scene scene;
    const double duration = scene.player.timeline().duration();
    bool ok = expect(duration > 0.0, "the fixture has a positive duration");
    scene.settle();
    ok = expect(scene.host.drag_to(*scene.figure_node, {100, 45}), "a mid-drag seeks") && ok;
    ok = expect(near(scene.player.timeline().time(), duration * 0.5),
                "the middle of the slot is half the timeline") &&
         ok;
    ok = expect(has_flag(scene.figure_node->dirty(), tessera::ui::Dirty::Paint),
                "scrubbing damages the node") &&
         ok;
    ok = expect(scene.host.drag_to(*scene.figure_node, {9999, 45}), "an over-drag still seeks") &&
         ok;
    ok = expect(near(scene.player.timeline().time(), duration),
                "past the right edge clamps to the end") &&
         ok;
    tessera::ui::Node stranger{88};
    ok = expect(!scene.host.drag_to(stranger, {10, 10}), "an unattached node cannot scrub") && ok;
    return ok;
}

std::string aria_value(const Node& node, const char* name) {
    for (const auto& pair : node.aria_attributes()) {
        if (pair.name == name) {
            return std::string(pair.value);
        }
    }
    return {};
}

bool step_announcements() {
    // ADR-135 slice 21: aria-live is declared at attach; aria-valuetext follows the resting
    // step, naming the task and its node, and rewrites only on transitions. The fixture task
    // "job" rests at "In" (t<0.2), travels, then rests at "Out" (t>=0.7833).
    Scene scene;
    bool ok = expect(aria_value(*scene.figure_node, "aria-live") == "polite",
                     "attach declares the live region");
    ok = expect(aria_value(*scene.figure_node, "aria-valuetext") == "job: In",
                "the first rest is announced at attach") &&
         ok;

    scene.player.play();
    (void)scene.host.tick(0.5); // travelling In -> Out
    ok = expect(aria_value(*scene.figure_node, "aria-valuetext") == "job: In to Out",
                "travelling announces both endpoints") &&
         ok;
    (void)scene.host.tick(0.5); // rested at Out
    ok = expect(aria_value(*scene.figure_node, "aria-valuetext") == "job: Out",
                "arrival announces the destination rest") &&
         ok;

    // A seek back rewrites the announcement immediately (same sync as click/drag).
    ok = expect(scene.host.drag_to(*scene.figure_node, {0, 45}), "scrubbing to the start seeks") &&
         ok;
    ok = expect(aria_value(*scene.figure_node, "aria-valuetext") == "job: In",
                "the seek back re-announces the first rest") &&
         ok;

    // Steady state rewrites nothing: further ticks at the same rest keep the value, and the
    // host never grows the node's pair count beyond its own two.
    (void)scene.host.tick(0.01);
    ok = expect(aria_value(*scene.figure_node, "aria-valuetext") == "job: In" &&
                    scene.figure_node->aria_attributes().size() <= 2,
                "steady ticks do not churn aria pairs") &&
         ok;
    return ok;
}

bool hover_tracking() {
    // ADR-135 slice 22: pointer_move follows node_at; changes damage, repeats do not.
    Scene scene;
    bool ok = expect(scene.host.hover_node(*scene.figure_node) == tessera::ui::figure::kNoFlowNode,
                     "no hover before any pointer move");
    scene.settle();
    ok = expect(scene.host.pointer_move(*scene.figure_node, {20, 40}),
                "moving onto a node changes hover") &&
         ok;
    ok = expect(scene.host.hover_node(*scene.figure_node) == 1, "the first node is hovered") && ok;
    ok = expect(has_flag(scene.figure_node->dirty(), tessera::ui::Dirty::Paint),
                "hover change damages the node") &&
         ok;
    ok = expect(!scene.host.pointer_move(*scene.figure_node, {30, 45}),
                "moving within the same node does not change hover") &&
         ok;
    ok = expect(scene.host.pointer_move(*scene.figure_node, {150, 40}),
                "moving to the second node changes hover") &&
         ok;
    ok = expect(scene.host.pointer_leave(*scene.figure_node), "leaving clears hover") && ok;
    ok = expect(!scene.host.pointer_leave(*scene.figure_node), "leaving twice changes nothing") &&
         ok;
    ok = expect(scene.host.hover_node(*scene.figure_node) == tessera::ui::figure::kNoFlowNode,
                "hover is empty after leave") &&
         ok;
    return ok;
}

} // namespace

int main() {
    bool ok = attach_detach_and_settled_idle();
    ok = whole_frame_damage_during_cue() && ok;
    ok = hidden_and_reduced_motion() && ok;
    ok = parked_ancestor_holds_time() && ok;
    ok = chart_slot_paints_textures() && ok;
    ok = contain_fit_scales_paint() && ok;
    ok = hit_testing_and_click_seek() && ok;
    ok = drag_scrubs_the_timeline() && ok;
    ok = step_announcements() && ok;
    ok = hover_tracking() && ok;
    return ok ? 0 : 1;
}
