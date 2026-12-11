// SPDX-License-Identifier: MIT
//
// FlowFigureBuilder / build_flow_figure (ADR-135): declarative nodes/edges/tasks/cues/emphasis
// compile to a Timeline, MotionPaths, derived leg/reveal windows and measured labels. Every
// assertion is a pure function of the authored data, so no clock, font file or GPU is involved.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/figure/flow_figure.hpp"
#include "tessera/ui/figure/flow_figure_spec.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <expected>
#include <iomanip>
#include <iostream>
#include <utility>

namespace {

using tessera::testing::err;
using tessera::ui::figure::build_flow_figure;
using tessera::ui::figure::CompiledEdge;
using tessera::ui::figure::CompiledFlowFigure;
using tessera::ui::figure::CompiledLabel;
using tessera::ui::figure::CompiledLabelLine;
using tessera::ui::figure::FlowCueId;
using tessera::ui::figure::FlowCuePlacement;
using tessera::ui::figure::FlowCueSpec;
using tessera::ui::figure::FlowEdgeId;
using tessera::ui::figure::FlowEdgeSpec;
using tessera::ui::figure::FlowEmphasisKind;
using tessera::ui::figure::FlowEmphasisSpec;
using tessera::ui::figure::FlowFigureBuilder;
using tessera::ui::figure::FlowFigureError;
using tessera::ui::figure::FlowFigureErrorCode;
using tessera::ui::figure::FlowFigureSpec;
using tessera::ui::figure::FlowLabelAlign;
using tessera::ui::figure::FlowNodeId;
using tessera::ui::figure::FlowNodeSpec;
using tessera::ui::figure::FlowRouteKind;
using tessera::ui::figure::FlowStepSpec;
using tessera::ui::figure::FlowTaskId;
using tessera::ui::figure::FlowTaskSpec;
using tessera::ui::figure::kNoFlowNode;

constexpr std::uint32_t kWidth = 370;
constexpr std::uint32_t kHeight = 160;
constexpr double kHold = 0.5;
constexpr double kTaskAFinish = 3.65; // 0.2+120/120 +0.3 +66/120 +0.2 +120/120 +0.4
                                      // (e2 is the vertical portal: length 66)

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        err() << "flow-build: " << message << "\n";
        ++failures;
    }
    return condition;
}

bool near(double lhs, double rhs, double tolerance = 1e-6) {
    return std::abs(lhs - rhs) <= tolerance;
}

const char* code_name(FlowFigureErrorCode code) {
    static constexpr const char* kNames[] = {
        "None",
        "EmptyFigure",
        "DuplicateFlowNodeId",
        "DuplicateEdgeId",
        "UnknownFlowNode",
        "UnknownFlowEdge",
        "InvalidBox",
        "InvalidTiming",
        "NonFiniteValue",
        "AmbiguousRoute",
        "NoRouteBetweenSteps",
        "NoRouteGeometry",
    };
    const auto index = static_cast<std::size_t>(code);
    return index < sizeof(kNames) / sizeof(kNames[0]) ? kNames[index] : "?";
}

// The shared fixture from the golden test: four boxes on two rows with orthogonal routes, two
// travelling tasks, a cue over "Hop" and two emphasis windows. Ids are builder-assigned (0).
struct Fixture {
    FlowNodeId n1 = 0;
    FlowNodeId n2 = 0;
    FlowNodeId n3 = 0;
    FlowNodeId n4 = 0;
    FlowEdgeId e1 = 0;
    FlowEdgeId e2 = 0;
    FlowEdgeId e3 = 0;
    FlowTaskId task_a = 0;
    FlowTaskId task_b = 0;
    FlowCueId cue = 0;
    CompiledFlowFigure figure;
};

// FlowNodeSpec: id, box, label, align, corner_radius, fill, border, label_color.
FlowNodeSpec box_node(FlowNodeId id, float x, float y, float w, float h, const char* label = "") {
    return FlowNodeSpec{
        .id = id, .box = {x, y, w, h}, .label = label, .label_align = FlowLabelAlign::Center};
}

// FlowEdgeSpec: id, from, to, route, waypoints, color, width, reveal, reveal_easing.
FlowEdgeSpec edge_of(FlowEdgeId id, FlowNodeId from, FlowNodeId to, FlowRouteKind route) {
    return FlowEdgeSpec{.id = id, .from = from, .to = to, .route = route, .width = 0.0F};
}

std::expected<Fixture, FlowFigureError> make_fixture(double duration = 0.0, double hold = kHold) {
    FlowFigureBuilder builder;
    builder.set_size({kWidth, kHeight});
    builder.set_hold(hold);
    builder.set_duration(duration);

    Fixture f;
    f.n1 = builder.add_node(box_node(kNoFlowNode, 10.0F, 63.0F, 70.0F, 34.0F, "Feed"));
    f.n2 = builder.add_node(box_node(kNoFlowNode, 150.0F, 13.0F, 70.0F, 34.0F, "Hop"));
    f.n3 = builder.add_node(box_node(kNoFlowNode, 150.0F, 113.0F, 70.0F, 34.0F, "Check"));
    f.n4 = builder.add_node(box_node(kNoFlowNode, 290.0F, 63.0F, 70.0F, 34.0F, "Done"));

    f.e1 = builder.add_edge(edge_of(0, f.n1, f.n2, FlowRouteKind::Orthogonal));
    f.e2 = builder.add_edge(edge_of(0, f.n2, f.n3, FlowRouteKind::Orthogonal));
    f.e3 = builder.add_edge(edge_of(0, f.n3, f.n4, FlowRouteKind::Orthogonal));

    // FlowStepSpec: at, hold, travel(0 = derive), via, easing.
    const auto step = [](FlowNodeId at, double hold) { return FlowStepSpec{at, hold, 0.0, 0, {}}; };
    // FlowTaskSpec: id, label, steps, start, color, radius.
    f.task_a = builder.add_task(
        FlowTaskSpec{0,
                     "A",
                     {step(f.n1, 0.2), step(f.n2, 0.3), step(f.n3, 0.2), step(f.n4, 0.4)},
                     0.0,
                     {},
                     0.0F});
    f.task_b = builder.add_task(
        FlowTaskSpec{0, "B", {step(f.n1, 0.1), step(f.n2, 0.2), step(f.n3, 0.3)}, 1.2, {}, 0.0F});
    // FlowCueSpec: id, target, position, placement, window, fade_in, fade_out, text.
    f.cue = builder.add_cue(
        FlowCueSpec{0, f.n2, {}, FlowCuePlacement::Above, {0.8, 2.0}, 0.15, 0.15, "Routing"});
    // FlowEmphasisSpec: target, kind, window, easing, color, width.
    builder.add_emphasis(FlowEmphasisSpec{f.n4, FlowEmphasisKind::Ring, {2.6, 3.4}, {}, {}, 0.0F});
    builder.add_emphasis(
        FlowEmphasisSpec{f.n2, FlowEmphasisKind::Highlight, {0.4, 1.2}, {}, {}, 0.0F});

    auto built = builder.build();
    if (!built) {
        return std::unexpected(built.error());
    }
    f.figure = std::move(*built);
    return f;
}

const CompiledEdge* edge_by_id(const CompiledFlowFigure& figure, FlowEdgeId id) {
    for (const CompiledEdge& edge : figure.edges) {
        if (edge.spec.id == id) {
            return &edge;
        }
    }
    return nullptr;
}

bool expect_error(const char* what, const FlowFigureSpec& spec, FlowFigureErrorCode code,
                  std::uint32_t ref = 0) {
    auto built = build_flow_figure(spec);
    if (built.has_value()) {
        err() << "flow-build: " << what << " built but expected " << code_name(code) << "\n";
        ++failures;
        return false;
    }
    bool ok = true;
    if (built.error().code != code) {
        err() << "flow-build: " << what << " gave " << code_name(built.error().code)
              << " but expected " << code_name(code) << "\n";
        ++failures;
        ok = false;
    }
    if (ref != 0 && built.error().ref != ref) {
        err() << "flow-build: " << what << " ref " << built.error().ref << " but expected " << ref
              << "\n";
        ++failures;
        ok = false;
    }
    return ok;
}

void happy_path_and_ids(const Fixture& f) {
    const CompiledFlowFigure& figure = f.figure;
    expect(figure.nodes.size() == 4 && figure.edges.size() == 3 && figure.tasks.size() == 2 &&
               figure.cues.size() == 1 && figure.emphasis.size() == 2,
           "the fixture compiles every authored element");

    expect(f.n1 != 0 && f.n2 != 0 && f.n3 != 0 && f.n4 != 0, "node ids are non-zero");
    expect(f.n1 != f.n2 && f.n1 != f.n3 && f.n1 != f.n4 && f.n2 != f.n3 && f.n2 != f.n4 &&
               f.n3 != f.n4,
           "node ids are unique");
    expect(f.e1 != 0 && f.e2 != 0 && f.e3 != 0 && f.e1 != f.e2 && f.e2 != f.e3 && f.e1 != f.e3,
           "edge ids are non-zero and unique");
    expect(f.task_a != 0 && f.task_b != 0 && f.task_a != f.task_b,
           "task ids are non-zero and unique");
    expect(f.cue != 0, "cue id is non-zero");

    expect(figure.nodes[0].id == f.n1 && figure.nodes[1].id == f.n2 && figure.nodes[2].id == f.n3 &&
               figure.nodes[3].id == f.n4,
           "node order follows declaration order");
    expect(figure.nodes[0].label == "Feed" && figure.nodes[1].label == "Hop" &&
               figure.nodes[2].label == "Check" && figure.nodes[3].label == "Done",
           "node labels follow declaration order");
    expect(figure.tasks[0].spec.id == f.task_a && figure.tasks[1].spec.id == f.task_b,
           "compiled tasks keep builder ids in order");
}

void derived_legs(const Fixture& f) {
    const CompiledFlowFigure& figure = f.figure;
    const auto& task = figure.tasks[0];
    expect(task.legs.size() == 3, "task A has one leg per travelled pair");
    if (task.legs.size() != 3) {
        return;
    }

    expect(near(task.legs[0].depart, 0.2), "task A's first leg departs at 0.2");
    expect(task.legs[0].arrive < task.legs[1].depart, "leg 0 arrives before leg 1 departs");
    expect(task.legs[1].arrive < task.legs[2].depart, "leg 1 arrives before leg 2 departs");
    for (const auto& leg : task.legs) {
        const double travel = leg.arrive - leg.depart;
        expect(travel > 0.0, "a derived leg takes positive time");
        expect(near(travel,
                    static_cast<double>(figure.edges[leg.edge].length) / figure.theme.task_speed),
               "derived travel equals routed length divided by theme.task_speed");
    }
    expect(near(task.finish, task.legs.back().arrive + 0.4),
           "task A finishes with its final 0.4 s hold");
    expect(near(task.finish, kTaskAFinish), "task A finish matches the derived schedule");
}

void derived_reveals(const Fixture& f) {
    const CompiledFlowFigure& figure = f.figure;
    const auto& task = figure.tasks[0];
    if (!expect(task.legs.size() == 3 && figure.edges.size() == 3, "fixture shape")) {
        return;
    }
    const CompiledEdge* e1 = edge_by_id(figure, f.e1);
    const CompiledEdge* e2 = edge_by_id(figure, f.e2);
    const CompiledEdge* e3 = edge_by_id(figure, f.e3);
    if (!expect(e1 != nullptr && e2 != nullptr && e3 != nullptr, "every edge compiles")) {
        return;
    }
    expect(near(e1->reveal_begin, task.legs[0].depart) && near(e1->reveal_end, task.legs[0].arrive),
           "e1 reveals over task A's first leg");
    expect(near(e2->reveal_begin, task.legs[1].depart) && near(e2->reveal_end, task.legs[1].arrive),
           "e2 reveals over task A's second leg");
    expect(near(e3->reveal_begin, task.legs[2].depart) && near(e3->reveal_end, task.legs[2].arrive),
           "e3 reveals over task A's third leg");
    expect(task.legs[0].depart < figure.tasks[1].legs[0].depart,
           "task A traverses e1 before task B");
    expect(task.legs[1].depart < figure.tasks[1].legs[1].depart,
           "task A traverses e2 before task B");
    // e2 joins the vertically stacked Hop->Check pair: the dominant axis is vertical, so the
    // portal must leave through Hop's bottom side and enter Check's top side (the gap is
    // 113 - (13+34) = 66 units). Leaving through the right sides instead hugged the right
    // edges and left stamp dots poking past the boxes.
    if (!e2->flat.empty() && !e2->flat.front().empty() && !e2->flat.back().empty()) {
        const auto& first = e2->flat.front().front();
        const auto& last = e2->flat.back().back();
        expect(near(first.x, 185.0F) && near(first.y, 47.0F),
               "the vertical orthogonal route starts at the source bottom-centre");
        expect(near(last.x, 185.0F) && near(last.y, 113.0F),
               "the vertical orthogonal route ends at the target top-centre");
        expect(near(e2->length, 66.0F), "the vertical portal is the straight gap length");
    }
}

void duration_derivation() {
    auto base = make_fixture();
    if (!expect(base.has_value(), "base fixture builds")) {
        return;
    }
    const CompiledFlowFigure& figure = base->figure;
    expect(near(figure.content_end, kTaskAFinish), "content ends with the latest task finish");
    expect(near(figure.timeline.duration(), figure.content_end + kHold),
           "duration is content end plus the figure hold");

    auto shorter = make_fixture(0.1);
    if (expect(shorter.has_value(), "shorter-duration fixture builds")) {
        expect(near(shorter->figure.timeline.duration(), figure.content_end + kHold),
               "an explicit shorter duration is raised to content end + hold");
    }
    auto longer = make_fixture(100.0);
    if (expect(longer.has_value(), "longer-duration fixture builds")) {
        expect(near(longer->figure.timeline.duration(), 100.0), "an explicit longer duration wins");
    }
}

void multiline_labels() {
    // ADR-135 slice 23: a label wider than its node box wraps into measured lines; the lines
    // stay inside the box, keep the authored words in order, and the whole-label rect is their
    // union. A label that fits keeps the historical single-run form (no lines stored).
    FlowFigureSpec spec;
    spec.size = {200, 120};
    FlowNodeSpec narrow = box_node(1, 0.0F, 0.0F, 40.0F, 60.0F, "alpha beta gamma delta");
    FlowNodeSpec wide = box_node(2, 100.0F, 0.0F, 40.0F, 60.0F, "In");
    spec.nodes = {narrow, wide};
    auto built = build_flow_figure(spec);
    if (!expect(built.has_value(), "the multiline figure builds")) {
        return;
    }
    if (!expect(built->node_labels.size() == 2, "both labels compile")) {
        return;
    }
    const CompiledLabel& wrapped = built->node_labels[0];
    expect(wrapped.lines.size() >= 2, "the long label wraps to multiple lines");
    expect(wrapped.rect.height > 14.0F, "the wrapped rect is taller than one line");
    std::string joined;
    for (const CompiledLabelLine& line : wrapped.lines) {
        expect(line.rect.x >= 0.0F && line.rect.right() <= 40.0F + 1e-3F,
               "each wrapped line stays inside the node box");
        if (!joined.empty()) {
            joined += " ";
        }
        joined += line.text;
    }
    expect(joined == "alpha beta gamma delta",
           "the wrapped lines keep the authored words in order");
    expect(built->node_labels[1].lines.empty(), "a fitting label keeps the single-run form");
}

void validation_errors() {
    expect_error("empty figure", FlowFigureSpec{}, FlowFigureErrorCode::EmptyFigure);

    FlowFigureSpec negative_box;
    negative_box.nodes = {box_node(1, 0.0F, 0.0F, -5.0F, 10.0F)};
    expect_error("negative-width box", negative_box, FlowFigureErrorCode::InvalidBox, 1);

    FlowFigureSpec duplicate_node;
    duplicate_node.nodes = {box_node(7, 0.0F, 0.0F, 10.0F, 10.0F),
                            box_node(7, 20.0F, 0.0F, 10.0F, 10.0F)};
    expect_error("duplicate node id", duplicate_node, FlowFigureErrorCode::DuplicateFlowNodeId, 7);

    FlowFigureSpec duplicate_edge;
    duplicate_edge.nodes = {box_node(1, 0.0F, 0.0F, 10.0F, 10.0F),
                            box_node(2, 40.0F, 0.0F, 10.0F, 10.0F)};
    duplicate_edge.edges = {edge_of(5, 1, 2, FlowRouteKind::Straight),
                            edge_of(5, 1, 2, FlowRouteKind::Straight)};
    expect_error("duplicate edge id", duplicate_edge, FlowFigureErrorCode::DuplicateEdgeId, 5);

    FlowFigureSpec unknown_edge_node;
    unknown_edge_node.nodes = {box_node(1, 0.0F, 0.0F, 10.0F, 10.0F)};
    unknown_edge_node.edges = {edge_of(1, 1, 99, FlowRouteKind::Straight)};
    expect_error("edge to unknown node", unknown_edge_node, FlowFigureErrorCode::UnknownFlowNode,
                 99);

    FlowFigureSpec unknown_step_node;
    unknown_step_node.nodes = {box_node(1, 0.0F, 0.0F, 10.0F, 10.0F)};
    unknown_step_node.tasks = {
        FlowTaskSpec{0, {}, {FlowStepSpec{99, 0.1, 0.0, 0, {}}}, 0.0, {}, 0.0F}};
    expect_error("task step at unknown node", unknown_step_node,
                 FlowFigureErrorCode::UnknownFlowNode, 99);

    FlowFigureSpec negative_start;
    negative_start.nodes = {box_node(1, 0.0F, 0.0F, 10.0F, 10.0F)};
    negative_start.tasks = {
        FlowTaskSpec{0, {}, {FlowStepSpec{1, 0.1, 0.0, 0, {}}}, -1.0, {}, 0.0F}};
    expect_error("negative task start", negative_start, FlowFigureErrorCode::InvalidTiming);

    FlowFigureSpec reversed_cue;
    reversed_cue.nodes = {box_node(1, 0.0F, 0.0F, 10.0F, 10.0F)};
    reversed_cue.cues = {
        FlowCueSpec{0, 1, {}, FlowCuePlacement::Above, {1.0, 0.5}, 0.15, 0.15, {}}};
    expect_error("cue window with end < begin", reversed_cue, FlowFigureErrorCode::InvalidTiming);
}

FlowFigureSpec parallel_edge_spec() {
    FlowFigureSpec spec;
    spec.size = {200, 100};
    spec.nodes = {box_node(1, 0.0F, 0.0F, 40.0F, 20.0F), box_node(2, 120.0F, 0.0F, 40.0F, 20.0F)};
    spec.edges = {edge_of(1, 1, 2, FlowRouteKind::Straight),
                  edge_of(2, 1, 2, FlowRouteKind::Orthogonal)};
    return spec;
}

void route_resolution() {
    FlowFigureSpec ambiguous = parallel_edge_spec();
    ambiguous.tasks = {
        FlowTaskSpec{0,
                     {},
                     {FlowStepSpec{1, 0.1, 0.0, 0, {}}, FlowStepSpec{2, 0.1, 0.0, 0, {}}},
                     0.0,
                     {},
                     0.0F}};
    expect_error("two parallel edges without via", ambiguous, FlowFigureErrorCode::AmbiguousRoute,
                 1);

    FlowFigureSpec via = parallel_edge_spec();
    via.tasks = {FlowTaskSpec{0,
                              {},
                              {FlowStepSpec{1, 0.1, 0.0, 2, {}}, FlowStepSpec{2, 0.1, 0.0, 0, {}}},
                              0.0,
                              {},
                              0.0F}};
    auto built = build_flow_figure(via);
    expect(built.has_value(), "naming the second edge with via resolves the parallel route");
    if (built && built->tasks.size() == 1 && built->tasks[0].legs.size() == 1) {
        expect(built->tasks[0].legs[0].edge == 1, "the via edge is the traversed compiled edge");
    }

    FlowFigureSpec unconnected;
    unconnected.size = {200, 100};
    unconnected.nodes = {box_node(1, 0.0F, 0.0F, 40.0F, 20.0F),
                         box_node(2, 120.0F, 0.0F, 40.0F, 20.0F)};
    unconnected.tasks = {
        FlowTaskSpec{0,
                     {},
                     {FlowStepSpec{1, 0.1, 0.0, 0, {}}, FlowStepSpec{2, 0.1, 0.0, 0, {}}},
                     0.0,
                     {},
                     0.0F}};
    expect_error("steps with no connecting edge", unconnected,
                 FlowFigureErrorCode::NoRouteBetweenSteps, 1);

    FlowFigureSpec unknown_via = parallel_edge_spec();
    unknown_via.tasks = {
        FlowTaskSpec{0,
                     {},
                     {FlowStepSpec{1, 0.1, 0.0, 999, {}}, FlowStepSpec{2, 0.1, 0.0, 0, {}}},
                     0.0,
                     {},
                     0.0F}};
    expect_error("step via unknown edge", unknown_via, FlowFigureErrorCode::UnknownFlowEdge, 999);
}

void labels_and_cue_bubble(const Fixture& f) {
    const CompiledFlowFigure& figure = f.figure;
    expect(figure.node_labels.size() == figure.nodes.size(), "node_labels is parallel to nodes");
    if (figure.node_labels.size() != figure.nodes.size()) {
        return;
    }
    for (std::size_t i = 0; i < figure.nodes.size(); ++i) {
        expect(figure.node_labels[i].text == figure.nodes[i].label,
               "each label carries its node's text");
    }

    const CompiledLabel& feed = figure.node_labels[0];
    const tessera::rendering::rhi::Rect& feed_box = figure.nodes[0].box;
    expect(!feed.text.empty() && feed.rect.width > 0.0F, "a non-empty label measures a width");
    expect(feed.rect.x >= feed_box.x && feed.rect.right() <= feed_box.right() + 0.01F,
           "the centered label starts and ends inside its node box");
    if (feed.rect.width <= feed_box.width) {
        expect(near(feed.rect.x + feed.rect.width * 0.5F, feed_box.x + feed_box.width * 0.5F, 0.01),
               "the label is horizontally centered in its box");
    }

    expect(figure.cues.size() == 1, "the cue compiles");
    if (figure.cues.empty()) {
        return;
    }
    const tessera::rendering::rhi::Rect& bubble = figure.cues[0].bubble;
    expect(bubble.x >= 0.0F && bubble.y >= 0.0F &&
               bubble.right() <= static_cast<float>(figure.size.width) + 0.01F &&
               bubble.bottom() <= static_cast<float>(figure.size.height) + 0.01F,
           "the cue bubble is clamped inside the authored figure bounds");
    expect(bubble.width > 16.0F, "the cue bubble is wider than its padding alone");
    expect(figure.cues[0].text.text == "Routing", "the cue label carries its text");
}

void builder_explicit_ids() {
    FlowFigureBuilder builder;
    FlowNodeSpec node = box_node(42, 0.0F, 0.0F, 10.0F, 10.0F);
    expect(builder.add_node(node) == 42, "an explicit non-zero node id is kept");
    node.id = 0;
    node.box = {20.0F, 0.0F, 10.0F, 10.0F};
    expect(builder.add_node(node) > 42, "the next auto-assigned node id follows the explicit one");
}

} // namespace

int main() {
    auto fixture = make_fixture();
    if (!expect(fixture.has_value(), "the shared fixture builds")) {
        err() << "flow-build: fixture error " << code_name(fixture.error().code) << ": "
              << fixture.error().message << "\n";
        return 1;
    }
    const Fixture& f = *fixture;

    happy_path_and_ids(f);
    derived_legs(f);
    derived_reveals(f);
    duration_derivation();
    multiline_labels();
    validation_errors();
    route_resolution();
    labels_and_cue_bubble(f);
    builder_explicit_ids();

    return failures == 0 ? 0 : 1;
}
