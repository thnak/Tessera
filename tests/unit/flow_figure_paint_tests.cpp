// SPDX-License-Identifier: MIT
//
// paint_flow_figure / flow_task_point / flow_figure_sample_state (ADR-135): a recording sink
// captures the flat paint commands so ordering, opacity, cue/emphasis windows and the task sample
// point are asserted without a GPU. Time is always an explicit seek on a copied Timeline.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/timeline.hpp"
#include "tessera/ui/figure/flow_figure.hpp"
#include "tessera/ui/figure/flow_figure_painter.hpp"
#include "tessera/ui/figure/flow_figure_spec.hpp"
#include "tessera/ui/paint/paint_sink.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Rect;
using tessera::testing::err;
using tessera::ui::animation::Timeline;
using tessera::ui::figure::CompiledFlowFigure;
using tessera::ui::figure::flow_figure_frame_changed;
using tessera::ui::figure::flow_figure_sample_state;
using tessera::ui::figure::flow_task_point;
using tessera::ui::figure::FlowCueId;
using tessera::ui::figure::FlowCueSpec;
using tessera::ui::figure::FlowEdgeId;
using tessera::ui::figure::FlowEdgeSpec;
using tessera::ui::figure::FlowEmphasisKind;
using tessera::ui::figure::FlowEmphasisSpec;
using tessera::ui::figure::FlowFigureBuilder;
using tessera::ui::figure::FlowFigureError;
using tessera::ui::figure::FlowFigurePaintOptions;
using tessera::ui::figure::FlowLabelAlign;
using tessera::ui::figure::FlowNodeId;
using tessera::ui::figure::FlowNodeSpec;
using tessera::ui::figure::FlowRouteKind;
using tessera::ui::figure::FlowStepSpec;
using tessera::ui::figure::FlowTaskSpec;
using tessera::ui::figure::paint_flow_figure;
using tessera::ui::paint::TextDraw;

constexpr std::uint32_t kWidth = 370;
constexpr std::uint32_t kHeight = 160;
constexpr double kHold = 0.5;
constexpr std::size_t kNpos = static_cast<std::size_t>(-1);

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        err() << "flow-paint: " << message << "\n";
        ++failures;
    }
    return condition;
}

bool near(double lhs, double rhs, double tolerance = 1e-5) {
    return std::abs(lhs - rhs) <= tolerance;
}

bool near(float lhs, float rhs, float tolerance = 1e-5F) {
    return std::abs(lhs - rhs) <= tolerance;
}

bool same_color(const Color& lhs, const Color& rhs, float tolerance = 1e-5F) {
    return near(lhs.r, rhs.r, tolerance) && near(lhs.g, rhs.g, tolerance) &&
           near(lhs.b, rhs.b, tolerance) && near(lhs.a, rhs.a, tolerance);
}

bool intersects(const Rect& lhs, const Rect& rhs) {
    return lhs.x < rhs.right() && rhs.x < lhs.right() && lhs.y < rhs.bottom() &&
           rhs.y < lhs.bottom();
}

enum class Kind : std::uint8_t { FillRect, FillRoundedRect, FillRoundedRing, Text };

// Every paint command the figure emits, flattened in call order.
class RecordingSink final : public tessera::ui::paint::PaintSink {
public:
    struct Event {
        Kind kind = Kind::FillRect;
        Rect rect;
        Color color;
        std::string text;
    };

    void fill_rect(const Rect& rect, const Color& color) override {
        events.push_back({Kind::FillRect, rect, color, {}});
    }
    void fill_rounded_rect(const Rect& rect, const Color& color, float /*radius*/) override {
        events.push_back({Kind::FillRoundedRect, rect, color, {}});
    }
    void fill_rounded_ring(const Rect& rect, const Color& color, float /*radius*/,
                           float /*width*/) override {
        events.push_back({Kind::FillRoundedRing, rect, color, {}});
    }
    void draw_text(const TextDraw& run) override {
        events.push_back({Kind::Text, run.rect, run.color, std::string(run.text)});
    }

    [[nodiscard]] std::size_t count(Kind kind, const Color& color) const {
        std::size_t total = 0;
        for (const Event& event : events) {
            if (event.kind == kind && same_color(event.color, color)) {
                ++total;
            }
        }
        return total;
    }

    [[nodiscard]] std::size_t count_color(const Color& color) const {
        std::size_t total = 0;
        for (const Event& event : events) {
            if (same_color(event.color, color)) {
                ++total;
            }
        }
        return total;
    }

    [[nodiscard]] std::size_t first(Kind kind, const Color& color) const {
        for (std::size_t i = 0; i < events.size(); ++i) {
            if (events[i].kind == kind && same_color(events[i].color, color)) {
                return i;
            }
        }
        return kNpos;
    }

    [[nodiscard]] std::size_t first_kind(Kind kind) const {
        for (std::size_t i = 0; i < events.size(); ++i) {
            if (events[i].kind == kind) {
                return i;
            }
        }
        return kNpos;
    }

    [[nodiscard]] std::size_t last(Kind kind, const Color& color) const {
        for (std::size_t i = events.size(); i > 0; --i) {
            if (events[i - 1].kind == kind && same_color(events[i - 1].color, color)) {
                return i - 1;
            }
        }
        return kNpos;
    }

    [[nodiscard]] bool has_text(std::string_view text) const {
        for (const Event& event : events) {
            if (event.kind == Kind::Text && event.text == text) {
                return true;
            }
        }
        return false;
    }

    std::vector<Event> events;
};

// The same four-box fixture the golden test pins.
std::expected<CompiledFlowFigure, FlowFigureError> make_figure() {
    FlowFigureBuilder builder;
    builder.set_size({kWidth, kHeight});
    builder.set_hold(kHold);

    const FlowNodeId n1 = builder.add_node(FlowNodeSpec{.box = {10.0F, 63.0F, 70.0F, 34.0F},
                                                        .label = "Feed",
                                                        .corner_radius = {},
                                                        .fill = {},
                                                        .border = {},
                                                        .label_color = {}});
    const FlowNodeId n2 = builder.add_node(FlowNodeSpec{.box = {150.0F, 13.0F, 70.0F, 34.0F},
                                                        .label = "Hop",
                                                        .corner_radius = {},
                                                        .fill = {},
                                                        .border = {},
                                                        .label_color = {}});
    const FlowNodeId n3 = builder.add_node(FlowNodeSpec{.box = {150.0F, 113.0F, 70.0F, 34.0F},
                                                        .label = "Check",
                                                        .corner_radius = {},
                                                        .fill = {},
                                                        .border = {},
                                                        .label_color = {}});
    const FlowNodeId n4 = builder.add_node(FlowNodeSpec{.box = {290.0F, 63.0F, 70.0F, 34.0F},
                                                        .label = "Done",
                                                        .corner_radius = {},
                                                        .fill = {},
                                                        .border = {},
                                                        .label_color = {}});

    builder.add_edge(FlowEdgeSpec{.from = n1,
                                  .to = n2,
                                  .route = FlowRouteKind::Orthogonal,
                                  .waypoints = {},
                                  .color = {},
                                  .width = 0.0F,
                                  .reveal = {},
                                  .reveal_easing = {}});
    builder.add_edge(FlowEdgeSpec{.from = n2,
                                  .to = n3,
                                  .route = FlowRouteKind::Orthogonal,
                                  .waypoints = {},
                                  .color = {},
                                  .width = 0.0F,
                                  .reveal = {},
                                  .reveal_easing = {}});
    builder.add_edge(FlowEdgeSpec{.from = n3,
                                  .to = n4,
                                  .route = FlowRouteKind::Orthogonal,
                                  .waypoints = {},
                                  .color = {},
                                  .width = 0.0F,
                                  .reveal = {},
                                  .reveal_easing = {}});

    builder.add_task(FlowTaskSpec{
        .label = "A",
        .steps =
            {FlowStepSpec{.at = n1, .hold = 0.2, .travel = 0.0, .via = {}, .travel_easing = {}},
             FlowStepSpec{.at = n2, .hold = 0.3, .travel = 0.0, .via = {}, .travel_easing = {}},
             FlowStepSpec{.at = n3, .hold = 0.2, .travel = 0.0, .via = {}, .travel_easing = {}},
             FlowStepSpec{.at = n4, .hold = 0.4, .travel = 0.0, .via = {}, .travel_easing = {}}},
        .start = 0.0,
        .color = {},
        .radius = 0.0F});
    builder.add_task(FlowTaskSpec{
        .label = "B",
        .steps =
            {FlowStepSpec{.at = n1, .hold = 0.1, .travel = 0.0, .via = {}, .travel_easing = {}},
             FlowStepSpec{.at = n2, .hold = 0.2, .travel = 0.0, .via = {}, .travel_easing = {}},
             FlowStepSpec{.at = n3, .hold = 0.3, .travel = 0.0, .via = {}, .travel_easing = {}}},
        .start = 1.2,
        .color = {},
        .radius = 0.0F});

    builder.add_cue(FlowCueSpec{.target = n2,
                                .placement = tessera::ui::figure::FlowCuePlacement::Above,
                                .window = {0.8, 2.0},
                                .fade_in = 0.15,
                                .fade_out = 0.15,
                                .text = "Routing"});
    builder.add_emphasis(FlowEmphasisSpec{.target = n4,
                                          .kind = FlowEmphasisKind::Ring,
                                          .window = {2.6, 3.4},
                                          .easing = {},
                                          .color = {},
                                          .width = 0.0F});
    builder.add_emphasis(FlowEmphasisSpec{.target = n2,
                                          .kind = FlowEmphasisKind::Highlight,
                                          .window = {0.4, 1.2},
                                          .easing = {},
                                          .color = {},
                                          .width = 0.0F});
    return builder.build();
}

Timeline seeked(const CompiledFlowFigure& figure, double t) {
    Timeline timeline = figure.timeline;
    timeline.seek(t);
    return timeline;
}

RecordingSink paint_at(const CompiledFlowFigure& figure, double t, float opacity = 1.0F,
                       FlowFigurePaintOptions options = {}) {
    const Timeline timeline = seeked(figure, t);
    RecordingSink sink;
    paint_flow_figure(figure, timeline,
                      {0.0F, 0.0F, static_cast<float>(kWidth), static_cast<float>(kHeight)},
                      opacity, sink, options);
    return sink;
}

void start_frame(const CompiledFlowFigure& figure) {
    const RecordingSink sink = paint_at(figure, 0.0);
    const Color& node_fill = figure.theme.node_fill;
    const Color& edge_track = figure.theme.edge_track;
    const Color& cue_fill = figure.theme.cue_fill;
    const Color& highlight = figure.theme.highlight;

    expect(!sink.events.empty(), "the start frame paints something");
    expect(sink.count(Kind::FillRect, edge_track) > 0, "edge tracks paint at t=0");
    expect(sink.count(Kind::FillRoundedRect, node_fill) == figure.nodes.size(),
           "every node fill paints at t=0");
    expect(sink.count(Kind::FillRoundedRect, cue_fill) == 0, "no cue bubble paints at t=0");
    expect(sink.count_color(highlight) == 0, "no emphasis paints at t=0");
    expect(!sink.has_text("Routing"), "no cue text paints at t=0");
}

void mid_frame_order(const CompiledFlowFigure& figure) {
    const RecordingSink sink = paint_at(figure, 1.0);
    const Color& node_fill = figure.theme.node_fill;
    const Color& cue_fill = figure.theme.cue_fill;
    const Color& task = figure.theme.task;

    const std::size_t node_fill_index = sink.first(Kind::FillRoundedRect, node_fill);
    const std::size_t first_text_index = sink.first_kind(Kind::Text);
    const std::size_t cue_index = sink.first(Kind::FillRoundedRect, cue_fill);
    const std::size_t last_dot_index = sink.last(Kind::FillRect, task);

    expect(node_fill_index != kNpos, "mid frame paints node fills");
    expect(first_text_index != kNpos, "mid frame paints node labels");
    expect(cue_index != kNpos, "mid frame paints the cue bubble inside its window");
    expect(last_dot_index != kNpos, "mid frame paints task dots");
    if (node_fill_index == kNpos || first_text_index == kNpos || cue_index == kNpos ||
        last_dot_index == kNpos) {
        return;
    }

    expect(node_fill_index < first_text_index, "node fills paint before their labels");
    expect(last_dot_index < cue_index, "task dots paint before the cue bubble");
    expect(sink.count(Kind::FillRoundedRect, cue_fill) == 1, "one cue bubble paints");
    expect(sink.has_text("Routing"), "the cue text paints inside its window");
}

void opacity_rules(const CompiledFlowFigure& figure) {
    const RecordingSink invisible = paint_at(figure, 1.0, 0.0F);
    expect(invisible.events.empty(), "opacity 0 emits no commands at all");

    const RecordingSink half = paint_at(figure, 0.0, 0.5F);
    const Color& node_fill = figure.theme.node_fill;
    // count() compares the full color including alpha, so at half opacity the fill no
    // longer equals the theme color; count by RGB here and check the halved alpha below.
    std::size_t node_fills = 0;
    for (const RecordingSink::Event& event : half.events) {
        if (event.kind == Kind::FillRoundedRect && near(event.color.r, node_fill.r) &&
            near(event.color.g, node_fill.g) && near(event.color.b, node_fill.b)) {
            ++node_fills;
        }
    }
    expect(node_fills == figure.nodes.size(), "half opacity still paints every node");
    for (const RecordingSink::Event& event : half.events) {
        if (event.kind == Kind::FillRoundedRect && near(event.color.r, node_fill.r) &&
            near(event.color.g, node_fill.g) && near(event.color.b, node_fill.b)) {
            expect(near(event.color.a, node_fill.a * 0.5F),
                   "opacity 0.5 halves the node fill alpha");
        }
    }
    // The full-opacity frame is the control for the halved alpha above.
    const RecordingSink full = paint_at(figure, 0.0, 1.0F);
    expect(full.count(Kind::FillRoundedRect, node_fill) == figure.nodes.size(),
           "opacity 1 paints the node fill at full alpha");
}

void task_point_sampling(const CompiledFlowFigure& figure) {
    const auto& task = figure.tasks[0];

    const Timeline before = seeked(figure, 0.1);
    const auto start = flow_task_point(figure, task, before);
    expect(near(start.x, 45.0F) && near(start.y, 80.0F),
           "before the first departure the dot rests on the Feed centre");

    const Timeline middle = seeked(figure, 2.0);
    const auto mid = flow_task_point(figure, task, middle);
    expect(std::isfinite(mid.x) && std::isfinite(mid.y), "a mid-leg sample is finite");
    expect(mid.x >= 0.0F && mid.x <= static_cast<float>(kWidth) && mid.y >= 0.0F &&
               mid.y <= static_cast<float>(kHeight),
           "a mid-leg sample stays inside the figure bounds");
    expect(!(near(mid.x, 185.0F) && near(mid.y, 30.0F)), "a mid-leg sample left the Hop centre");
    expect(!(near(mid.x, 185.0F) && near(mid.y, 130.0F)),
           "a mid-leg sample has not reached the Check centre");
    expect(mid.x > 150.0F && mid.x < 220.0F, "the sample is on the Hop-Check route");

    const Timeline after = seeked(figure, figure.timeline.duration());
    const auto end = flow_task_point(figure, task, after);
    expect(near(end.x, 325.0F) && near(end.y, 80.0F),
           "after the last arrival the dot rests on the Done centre");
}

void frame_state_changes(const CompiledFlowFigure& figure) {
    const Timeline a = seeked(figure, 0.9);
    const Timeline same = seeked(figure, 0.9);
    const auto state_a = flow_figure_sample_state(figure, a);
    const auto state_same = flow_figure_sample_state(figure, same);
    expect(!flow_figure_frame_changed(state_a, state_same),
           "identical times sample identical frame state");

    const Timeline b = seeked(figure, 0.95);
    const auto state_b = flow_figure_sample_state(figure, b);
    expect(flow_figure_frame_changed(state_a, state_b),
           "a frame across the cue fade-in is reported as changed");
    expect(!state_a.cue_alpha.empty() && !state_b.cue_alpha.empty(),
           "the sampled state records cue alpha");
    if (!state_a.cue_alpha.empty() && !state_b.cue_alpha.empty()) {
        expect(!near(state_a.cue_alpha[0], state_b.cue_alpha[0], 1e-9),
               "the cue alpha moved across the fade-in");
    }
}

void paint_options(const CompiledFlowFigure& figure) {
    FlowFigurePaintOptions no_text;
    no_text.paint_text = false;
    const RecordingSink textless = paint_at(figure, 1.0, 1.0F, no_text);
    expect(textless.first_kind(Kind::Text) == kNpos, "paint_text=false suppresses draw_text");
    expect(textless.count(Kind::FillRoundedRect, figure.theme.node_fill) == figure.nodes.size(),
           "paint_text=false still paints the node fills");

    FlowFigurePaintOptions no_cues;
    no_cues.paint_cues = false;
    const RecordingSink cueless = paint_at(figure, 1.0, 1.0F, no_cues);
    expect(cueless.count(Kind::FillRoundedRect, figure.theme.cue_fill) == 0,
           "paint_cues=false suppresses the cue bubble");
    expect(!cueless.has_text("Routing"), "paint_cues=false suppresses the cue text");
    expect(cueless.count(Kind::FillRoundedRect, figure.theme.node_fill) == figure.nodes.size(),
           "paint_cues=false still paints the node fills");
}

void clamp_to_border_box(const CompiledFlowFigure& figure) {
    const Timeline timeline = seeked(figure, 0.0);
    RecordingSink sink;
    // A box smaller than the 370x160 figure, so several route stamps and the dots would fall
    // outside it without clamping. {0,0,200,100} keeps part of the first two edges in view, so
    // the assertion below is not vacuous.
    const Rect box{0.0F, 0.0F, 200.0F, 100.0F};
    paint_flow_figure(figure, timeline, box, 1.0F, sink);

    // Only fill_rect commands are route stamps and task dots. Node fills, labels, cues and
    // emphasis are figure-anchored rounded shapes, outside this clamp's scope. The clamp skips
    // empty intersections, so a recorded fill_rect is never zero-size and every one intersects.
    std::size_t stamps = 0;
    bool intersects_box = true;
    for (const RecordingSink::Event& event : sink.events) {
        if (event.kind != Kind::FillRect) {
            continue;
        }
        ++stamps;
        intersects_box = intersects(event.rect, box) && intersects_box;
    }
    expect(stamps > 0, "the smaller border box still paints route stamps");
    expect(intersects_box, "every fill_rect stamp and dot intersects the border box");
}

} // namespace

int main() {
    auto built = make_figure();
    if (!expect(built.has_value(), "the fixture builds")) {
        err() << "flow-paint: build failed: " << built.error().message << "\n";
        return 1;
    }
    const CompiledFlowFigure& figure = *built;

    start_frame(figure);
    mid_frame_order(figure);
    opacity_rules(figure);
    task_point_sampling(figure);
    frame_state_changes(figure);
    paint_options(figure);
    clamp_to_border_box(figure);

    return failures == 0 ? 0 : 1;
}
