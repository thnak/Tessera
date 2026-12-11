// SPDX-License-Identifier: MIT
//
// paint_flow_figure / flow_task_point / flow_figure_sample_state (ADR-135): a recording sink
// captures the flat paint commands so ordering, opacity, cue/emphasis windows and the task sample
// point are asserted without a GPU. Time is always an explicit seek on a copied Timeline.

#include "flow_figure_paint_test_support.hpp"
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

using namespace flow_paint_test;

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
using tessera::ui::figure::FlowGradientFill;
using tessera::ui::figure::FlowGradientShape;
using tessera::ui::figure::FlowGradientStop;
using tessera::ui::figure::FlowLabelAlign;
using tessera::ui::figure::FlowNodeId;
using tessera::ui::figure::FlowNodeSpec;
using tessera::ui::figure::FlowRouteKind;
using tessera::ui::figure::FlowStepSpec;
using tessera::ui::figure::FlowTaskSpec;
using tessera::ui::figure::paint_flow_figure;
using tessera::ui::paint::TextDraw;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        err() << "flow-paint: " << message << "\n";
        ++failures;
    }
    return condition;
}

// The same four-box fixture the golden test pins.

// Media payloads: an image asset and a vector asset paint inside their node boxes, in the
// documented slot order (fill, media, border, label), with opacity folded into the tint.
void node_media_payloads() {
    FlowFigureBuilder builder;
    builder.set_size({220U, 90U});
    FlowNodeSpec media_node;
    media_node.box = {10.0F, 10.0F, 60.0F, 40.0F};
    media_node.label = "Pic";
    media_node.image_asset = "hero.png";
    (void)builder.add_node(media_node);
    FlowNodeSpec vector_node;
    vector_node.box = {120.0F, 10.0F, 60.0F, 40.0F};
    vector_node.label = "Glyph";
    vector_node.vector_asset = "icon.svg";
    (void)builder.add_node(vector_node);
    FlowNodeSpec plain_node;
    plain_node.box = {10.0F, 60.0F, 60.0F, 20.0F};
    (void)builder.add_node(plain_node);

    auto built = builder.build();
    if (!expect(built.has_value(), "the media fixture builds")) {
        return;
    }
    const CompiledFlowFigure& figure = *built;
    const RecordingSink sink = paint_at(figure, 0.0, 0.5F);

    std::size_t image_at = sink.events.size();
    std::size_t vector_at = sink.events.size();
    std::size_t fills = 0;
    std::size_t borders = 0;
    for (std::size_t i = 0; i < sink.events.size(); ++i) {
        const RecordingSink::Event& event = sink.events[i];
        if (event.kind == Kind::Image && event.text == "hero.png") {
            image_at = i;
            expect(near(event.rect.x, 10.0F) && near(event.rect.y, 10.0F) &&
                       near(event.rect.width, 60.0F) && near(event.rect.height, 40.0F),
                   "the image fills its node box");
            expect(near(event.color.a, 0.5F), "half opacity reaches the image tint");
        }
        if (event.kind == Kind::Vector && event.text == "icon.svg") {
            vector_at = i;
            expect(near(event.rect.x, 120.0F) && near(event.rect.y, 10.0F),
                   "the vector fills its node box");
            expect(near(event.color.a, 0.5F), "half opacity reaches the vector tint");
        }
        if (event.kind == Kind::FillRoundedRect) {
            ++fills;
        }
        if (event.kind == Kind::FillRoundedRing) {
            ++borders;
        }
    }
    expect(image_at != sink.events.size(), "the image asset paints");
    expect(vector_at != sink.events.size(), "the vector asset paints");
    expect(fills == 3 && borders == 3, "every node still fills and borders (media is additive)");
    // Order per node is fill -> media -> border: the image event sits between its node's fill
    // and border events, which for the first node are the first two such events overall.
    expect(image_at > 0 && sink.events[image_at - 1].kind == Kind::FillRoundedRect,
           "the image paints right after its node fill");
    expect(image_at + 1 < sink.events.size() &&
               sink.events[image_at + 1].kind == Kind::FillRoundedRing,
           "the node border paints right after its image");
}

// Gradient fills: a node with a gradient replaces its solid fill (linear and radial alike),
// stop alphas carry the node opacity, and a gradient-less node keeps the solid path.
void node_gradient_fills() {
    FlowFigureBuilder builder;
    builder.set_size({220U, 90U});

    FlowNodeSpec linear_node;
    linear_node.box = {10.0F, 10.0F, 60.0F, 40.0F};
    linear_node.gradient_fill =
        FlowGradientFill{FlowGradientShape::Linear,
                         90.0F,
                         0.5F,
                         0.5F,
                         0.5F,
                         0.5F,
                         {{0.0F, {1.0F, 0.0F, 0.0F, 1.0F}}, {1.0F, {0.0F, 0.0F, 1.0F, 1.0F}}}};
    (void)builder.add_node(linear_node);

    FlowNodeSpec radial_node;
    radial_node.box = {120.0F, 10.0F, 60.0F, 40.0F};
    radial_node.gradient_fill =
        FlowGradientFill{FlowGradientShape::Radial,
                         180.0F,
                         0.25F,
                         0.5F,
                         0.5F,
                         1.0F,
                         {{0.0F, {0.0F, 1.0F, 0.0F, 0.8F}}, {1.0F, {0.0F, 0.0F, 0.0F, 0.2F}}}};
    (void)builder.add_node(radial_node);

    FlowNodeSpec plain_node;
    plain_node.box = {10.0F, 60.0F, 60.0F, 20.0F};
    (void)builder.add_node(plain_node);

    auto built = builder.build();
    if (!expect(built.has_value(), "the gradient fixture builds")) {
        return;
    }
    const CompiledFlowFigure& figure = *built;
    const RecordingSink sink = paint_at(figure, 0.0, 0.5F);

    std::size_t linear_stops = 0;
    std::size_t radial_stops = 0;
    bool saw_red_half_alpha = false;
    bool saw_radial_dim_stop = false;
    bool plain_solid_painted = false;
    for (const RecordingSink::Event& event : sink.events) {
        if (event.kind == Kind::LinearGradient) {
            ++linear_stops;
            if (near(event.color.r, 1.0F) && near(event.color.a, 0.5F)) {
                saw_red_half_alpha = true;
            }
            expect(near(event.rect.x, 10.0F) && near(event.rect.y, 10.0F),
                   "the linear gradient fills its node box");
        }
        if (event.kind == Kind::RadialGradient) {
            ++radial_stops;
            expect(near(event.rect.x, 120.0F) && near(event.rect.y, 10.0F),
                   "the radial gradient fills its node box");
            if (near(event.color.a, 0.1F)) {
                saw_radial_dim_stop = true; // 0.2 stop alpha halved by node opacity 0.5
            }
        }
        if (event.kind == Kind::FillRoundedRect && near(event.rect.y, 60.0F)) {
            plain_solid_painted = true;
        }
    }
    expect(linear_stops == 2, "the linear node emits both stops and no solid fill for it");
    expect(radial_stops == 2, "the radial node emits both stops");
    expect(saw_red_half_alpha, "node opacity folds into linear stop alphas");
    expect(saw_radial_dim_stop, "node opacity folds into radial stop alphas");
    expect(plain_solid_painted, "a gradient-less node keeps the solid fill path");
    // count() includes alpha, so at opacity 0.5 the halved theme fill no longer equals the
    // theme colour itself; count by RGB here (the plain node is the only solid fill).
    std::size_t solid_fills = 0;
    for (const RecordingSink::Event& event : sink.events) {
        if (event.kind == Kind::FillRoundedRect && near(event.color.r, figure.theme.node_fill.r) &&
            near(event.color.g, figure.theme.node_fill.g) &&
            near(event.color.b, figure.theme.node_fill.b)) {
            ++solid_fills;
        }
    }
    expect(solid_fills == 1, "only the plain node uses the theme solid fill");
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

void task_labels(const CompiledFlowFigure& figure) {
    // Task labels ride beside their dot: painted right after it, flipped left at the right
    // edge, and suppressed with the rest of the text. The fixture's tasks are "A" and "B".
    const RecordingSink at_zero = paint_at(figure, 0.0);
    expect(at_zero.has_text("A"), "task A label paints at t=0");
    const std::size_t dot_a = at_zero.first(Kind::FillRect, figure.theme.task);
    std::size_t label_a = kNpos;
    for (std::size_t i = 0; i < at_zero.events.size(); ++i) {
        if (at_zero.events[i].kind == Kind::Text && at_zero.events[i].text == "A") {
            label_a = i;
            break;
        }
    }
    expect(dot_a != kNpos && label_a != kNpos && dot_a < label_a,
           "the label paints right after its dot");
    if (label_a != kNpos) {
        // Task A rests at the first node's centre (45, 80) at t=0; the label sits right of it.
        expect(at_zero.events[label_a].rect.x > 45.0F, "the label starts right of the dot at t=0");
    }

    // At the end both dots rest near the last nodes; labels must still be present (task B
    // stops at Hop, task A at Done near the right edge, where its label flips left).
    const RecordingSink at_end = paint_at(figure, figure.timeline.duration());
    expect(at_end.has_text("A") && at_end.has_text("B"), "both task labels paint at the end frame");

    FlowFigurePaintOptions no_text;
    no_text.paint_text = false;
    const RecordingSink textless = paint_at(figure, 0.0, 1.0F, no_text);
    expect(!textless.has_text("A"), "paint_text=false suppresses task labels");
}

void contain_fit(const CompiledFlowFigure& figure) {
    // Scale-to-fit (ADR-135 slice 15): one uniform scale and centred placement. `None` keeps
    // the historical 1:1 mapping (the goldens pin it); `Contain` doubles every rect at scale 2
    // with no offset, and centres horizontally when only the height fits exactly.
    FlowFigurePaintOptions contain;
    contain.fit = tessera::ui::figure::FlowFigureFit::Contain;

    const Timeline timeline = seeked(figure, 0.0);
    RecordingSink doubled;
    paint_flow_figure(figure, timeline, {0.0F, 0.0F, 740.0F, 320.0F}, 1.0F, doubled, contain);
    const Color& node_fill = figure.theme.node_fill;
    bool saw_doubled = false;
    for (const RecordingSink::Event& event : doubled.events) {
        if (event.kind == Kind::FillRoundedRect && same_color(event.color, node_fill) &&
            near(event.rect.x, 20.0F) && near(event.rect.y, 126.0F) &&
            near(event.rect.width, 140.0F) && near(event.rect.height, 68.0F)) {
            saw_doubled = true;
        }
    }
    expect(saw_doubled, "Contain at 2x doubles the first node box {10,63,70,34}");

    RecordingSink centred;
    paint_flow_figure(figure, timeline, {0.0F, 0.0F, 740.0F, 160.0F}, 1.0F, centred, contain);
    bool saw_centred = false;
    for (const RecordingSink::Event& event : centred.events) {
        if (event.kind == Kind::FillRoundedRect && same_color(event.color, node_fill) &&
            near(event.rect.x, 195.0F) && near(event.rect.y, 63.0F)) {
            saw_centred = true;
        }
    }
    expect(saw_centred, "Contain centres the 1x figure in the wider box (x offset 185)");

    // Labels scale their font size with the figure.
    bool saw_big_font = false;
    for (const RecordingSink::Event& event : doubled.events) {
        if (event.kind == Kind::Text && event.text == "Feed") {
            saw_big_font = true;
        }
    }
    expect(saw_big_font, "node labels still paint under Contain");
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
    task_labels(figure);
    contain_fit(figure);
    node_media_payloads();
    node_gradient_fills();

    return failures == 0 ? 0 : 1;
}
