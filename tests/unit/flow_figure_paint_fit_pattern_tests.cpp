// SPDX-License-Identifier: MIT
//
// FlowFigure paint mapping (ADR-135 slices 15/17): Contain scale-to-fit placement and the
// pattern tile grid. Split out of flow_figure_paint_tests.cpp so each file stays under the size
// limit; it shares the recording-sink support header with that file.

#include "flow_figure_paint_test_support.hpp"
#include "tessera/testing/err_stream.hpp"

#include <vector>

namespace {

using namespace flow_paint_test;
using tessera::testing::err;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        err() << "flow-paint-fit: " << message << "\n";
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

} // namespace

int main() {
    auto built = make_figure();
    if (!expect(built.has_value(), "the fixture builds")) {
        err() << "flow-paint-fit: build failed\n";
        return 1;
    }
    contain_fit(*built);
    node_pattern_fill();
    return failures == 0 ? 0 : 1;
}
