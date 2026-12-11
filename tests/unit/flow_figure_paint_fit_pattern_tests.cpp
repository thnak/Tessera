// SPDX-License-Identifier: MIT
//
// FlowFigure paint extras (ADR-135 slices 15/17/18): Contain scale-to-fit placement, the
// pattern tile grid and dashed edge strokes. Split out of flow_figure_paint_tests.cpp so each
// file stays under the size limit; it shares the recording-sink support header with that file.

#include "flow_figure_paint_test_support.hpp"
#include "tessera/testing/err_stream.hpp"

#include <vector>

namespace {

using namespace flow_paint_test;
using tessera::testing::err;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        err() << "flow-paint-extras: " << message << "\n";
        ++failures;
    }
    return condition;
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

void node_pattern_fill() {
    // ADR-135 slice 17: the pattern asset tiles the node box in square cells; edge cells are
    // clipped samples (uv), not stretched fits. The tint carries the node opacity.
    FlowFigureBuilder builder;
    builder.set_size({220U, 90U});
    FlowNodeSpec patterned;
    patterned.box = {10.0F, 10.0F, 70.0F, 34.0F};
    patterned.pattern_asset = "tiles.png";
    patterned.pattern_size = 20.0F;
    (void)builder.add_node(patterned);
    FlowNodeSpec disabled;
    disabled.box = {120.0F, 10.0F, 60.0F, 40.0F};
    disabled.pattern_asset = "tiles.png";
    disabled.pattern_size = 0.0F; // zero size disables the pattern
    (void)builder.add_node(disabled);
    (void)builder.add_node(FlowNodeSpec{.box = {10.0F, 60.0F, 60.0F, 20.0F},
                                        .label = {},
                                        .corner_radius = {},
                                        .fill = {},
                                        .border = {},
                                        .label_color = {}});

    auto built = builder.build();
    if (!expect(built.has_value(), "the pattern fixture builds")) {
        return;
    }
    const RecordingSink sink = paint_at(*built, 0.0, 0.5F);

    std::vector<const RecordingSink::Event*> tiles;
    for (const RecordingSink::Event& event : sink.events) {
        if (event.kind == Kind::Image && event.text == "tiles.png") {
            tiles.push_back(&event);
        }
    }
    // 70x34 box at 20px cells: 4 columns (20,20,20,10) x 2 rows (20,14) = 8 cells; the
    // zero-sized pattern on the second node contributes none.
    expect(tiles.size() == 8, "the pattern tiles the box in a 4x2 grid");
    if (tiles.size() != 8) {
        return;
    }
    const RecordingSink::Event& first = *tiles.front();
    expect(near(first.rect.x, 10.0F) && near(first.rect.y, 10.0F) &&
               near(first.rect.width, 20.0F) && near(first.rect.height, 20.0F),
           "the first cell is a full tile at the box origin");
    expect(near(first.uv.x, 0.0F) && near(first.uv.width, 1.0F), "the first cell samples all");
    expect(near(first.color.a, 0.5F), "half opacity reaches the tile tint");
    const RecordingSink::Event& corner = *tiles.back();
    expect(near(corner.rect.x, 70.0F) && near(corner.rect.width, 10.0F) &&
               near(corner.rect.height, 14.0F),
           "the corner cell is the clipped remainder");
    expect(near(corner.uv.x, 0.0F) && near(corner.uv.y, 0.0F) && near(corner.uv.width, 0.5F) &&
               near(corner.uv.height, 0.7F),
           "the corner cell samples the clipped leading portion of the asset");
}

void dashed_edges() {
    // ADR-135 slice 18: dash_on/dash_off runs along the route, phase from the route start,
    // shared by the muted track. A horizontal 100px edge at y=40 with 10 on / 5 off: stamps
    // exist in the first on-run and the second, and none in the first off-gap.
    FlowFigureBuilder builder;
    builder.set_size({200U, 80U});
    FlowNodeSpec left;
    left.box = {0.0F, 30.0F, 20.0F, 20.0F};
    FlowNodeSpec right;
    right.box = {120.0F, 30.0F, 20.0F, 20.0F};
    const FlowNodeId a = builder.add_node(left);
    const FlowNodeId b = builder.add_node(right);
    FlowEdgeSpec edge;
    edge.from = a;
    edge.to = b;
    edge.route = tessera::ui::figure::FlowRouteKind::Straight;
    edge.color = Color{0.9F, 0.2F, 0.2F, 1.0F};
    edge.dash_on = 10.0F;
    edge.dash_off = 5.0F;
    (void)builder.add_edge(edge);
    auto built = builder.build();
    if (!expect(built.has_value(), "the dashed fixture builds")) {
        return;
    }
    const RecordingSink sink = paint_at(*built, 0.0);

    // The route runs (20,40) -> (120,40); the track colour isolates its stamps from nodes/dots.
    const Color& track = edge.color.value();
    bool in_first_on = false;
    bool in_first_off = false;
    bool in_second_on = false;
    std::size_t stamps = 0;
    for (const RecordingSink::Event& event : sink.events) {
        if (event.kind != Kind::FillRect || !same_color(event.color, track)) {
            continue;
        }
        ++stamps;
        const float cx = event.rect.x + event.rect.width * 0.5F;
        if (cx >= 22.0F && cx <= 29.0F) {
            in_first_on = true;
        }
        if (cx >= 31.0F && cx <= 34.0F) {
            in_first_off = true;
        }
        if (cx >= 36.0F && cx <= 44.0F) {
            in_second_on = true;
        }
    }
    expect(stamps > 40, "the dashed track stamps most of the route");
    expect(in_first_on, "stamps paint inside the first on-run");
    expect(!in_first_off, "no stamps paint inside the first off-gap");
    expect(in_second_on, "stamps return in the second on-run (phase is continuous)");

    // Solid fallback: a zero leg disables dashing entirely (more stamps than the dashed run).
    FlowFigureBuilder solid_builder;
    solid_builder.set_size({200U, 80U});
    (void)solid_builder.add_node(left);
    (void)solid_builder.add_node(right);
    FlowEdgeSpec solid_edge = edge;
    solid_edge.dash_off = 0.0F;
    (void)solid_builder.add_edge(solid_edge);
    auto solid_built = solid_builder.build();
    if (!expect(solid_built.has_value(), "the solid fixture builds")) {
        return;
    }
    const RecordingSink solid = paint_at(*solid_built, 0.0);
    std::size_t solid_stamps = 0;
    for (const RecordingSink::Event& event : solid.events) {
        if (event.kind == Kind::FillRect && same_color(event.color, track)) {
            ++solid_stamps;
        }
    }
    expect(solid_stamps > stamps, "dash_off=0 falls back to a continuous stroke");
}

void hover_ring() {
    // ADR-135 slice 22: the hover ring is a static Highlight on the hovered node, emitted
    // regardless of the timeline (t=0 has no emphasis windows open in the fixture).
    auto built = make_figure();
    if (!expect(built.has_value(), "the fixture builds")) {
        return;
    }
    const CompiledFlowFigure& figure = *built;

    FlowFigurePaintOptions hovered;
    hovered.hover_node = figure.nodes.front().id;
    const RecordingSink sink = paint_at(figure, 0.0, 1.0F, hovered);
    const Color& highlight = figure.theme.highlight;
    std::size_t rings = 0;
    bool on_first_node = false;
    for (const RecordingSink::Event& event : sink.events) {
        if (event.kind == Kind::FillRoundedRing && same_color(event.color, highlight)) {
            ++rings;
            const Rect& box = figure.nodes.front().box;
            on_first_node = near(event.rect.x, box.x) && near(event.rect.y, box.y) &&
                            near(event.rect.width, box.width) &&
                            near(event.rect.height, box.height);
        }
    }
    expect(rings == 1 && on_first_node, "exactly one hover ring on the hovered node");

    const RecordingSink plain = paint_at(figure, 0.0, 1.0F);
    std::size_t plain_rings = 0;
    for (const RecordingSink::Event& event : plain.events) {
        if (event.kind == Kind::FillRoundedRing && same_color(event.color, highlight)) {
            ++plain_rings;
        }
    }
    expect(plain_rings == 0, "no hover ring without a hovered node");
}

void multiline_emission() {
    // ADR-135 slice 23: a wrapped node label paints one run per line (the sink never lays out
    // text), in order, each at its built rect.
    FlowFigureBuilder builder;
    builder.set_size({200U, 120U});
    FlowNodeSpec narrow;
    narrow.box = {0.0F, 0.0F, 40.0F, 60.0F};
    narrow.label = "alpha beta gamma delta";
    (void)builder.add_node(narrow);
    auto built = builder.build();
    if (!expect(built.has_value(), "the multiline paint fixture builds")) {
        return;
    }
    const RecordingSink sink = paint_at(*built, 0.0);
    std::string joined;
    std::size_t runs = 0;
    for (const RecordingSink::Event& event : sink.events) {
        if (event.kind != Kind::Text) {
            continue;
        }
        ++runs;
        if (!joined.empty()) {
            joined += " ";
        }
        joined += event.text;
        expect(event.rect.width <= 40.0F, "each emitted line fits the node box width");
    }
    expect(runs >= 2, "the wrapped label paints multiple runs");
    expect(joined == "alpha beta gamma delta", "the runs spell the label in order");
}

} // namespace

int main() {
    auto built = make_figure();
    if (!expect(built.has_value(), "the fixture builds")) {
        err() << "flow-paint-fit: build failed\n";
        return 1;
    }
    contain_fit(*built);
    node_pattern_fill();
    dashed_edges();
    hover_ring();
    multiline_emission();
    return failures == 0 ? 0 : 1;
}
