// SPDX-License-Identifier: MIT
//
// Golden frames of a compiled FlowFigure. The builder turns the declarative nodes/edges/tasks/cues/
// emphasis into a Timeline plus motion paths; each frame is a pure function of the seek time, so
// the test seeks fixed instants and compares RGBA8 pixels bit-exactly against
// tests/golden/baseline/flow_figure/*.png. Regenerate with `--update-goldens`.

#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/rendering/software/cpu_canvas.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/figure/flow_figure.hpp"
#include "tessera/ui/figure/flow_figure_painter.hpp"
#include "tessera/ui/paint/paint_sink.hpp"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include <stb_image.h>
#include <stb_image_write.h>

#ifndef TESSERA_FLOW_FIGURE_GOLDEN_DIR
#error "TESSERA_FLOW_FIGURE_GOLDEN_DIR must point at tests/golden/baseline/flow_figure"
#endif

namespace {

using namespace tessera;
namespace rhi = tessera::rendering::rhi;
using ui::figure::CompiledFlowFigure;
using ui::figure::flow_task_point;
using ui::figure::FlowCueSpec;
using ui::figure::FlowEdgeSpec;
using ui::figure::FlowEmphasisKind;
using ui::figure::FlowEmphasisSpec;
using ui::figure::FlowFigureBuilder;
using ui::figure::FlowFigureError;
using ui::figure::FlowNodeSpec;
using ui::figure::FlowRouteKind;
using ui::figure::FlowStepSpec;
using ui::figure::FlowTaskSpec;
using ui::figure::paint_flow_figure;

constexpr std::uint32_t kWidth = 370;
constexpr std::uint32_t kHeight = 190;
constexpr double kHold = 0.5;

bool update_goldens = false;
int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        testing::err() << "flow-figure-golden: " << message << "\n";
        ++failures;
    }
    return condition;
}

// Forwards the paint pass's solid shapes to the CPU canvas. The canvas has no rounded rasterizer,
// so rounded fills become their axis-aligned box and rounded rings become the four edge strips of
// PaintSink's default: a deterministic approximation the goldens pin rather than a tolerance.
class CanvasSink final : public ui::paint::PaintSink {
public:
    explicit CanvasSink(rendering::software::CpuCanvas& canvas)
        : canvas_(canvas) {}

    void fill_rect(const rhi::Rect& rect, const rhi::Color& color) override {
        canvas_.fill_rect(rect, color);
    }

    void fill_rounded_rect(const rhi::Rect& rect, const rhi::Color& color,
                           float /*radius*/) override {
        canvas_.fill_rect(rect, color);
    }

    void fill_rounded_ring(const rhi::Rect& rect, const rhi::Color& color, float /*radius*/,
                           float width) override {
        const float middle = rect.height - 2.0f * width;
        canvas_.fill_rect({rect.x, rect.y, rect.width, width}, color);
        canvas_.fill_rect({rect.x + rect.width - width, rect.y + width, width, middle}, color);
        canvas_.fill_rect({rect.x, rect.y + rect.height - width, rect.width, width}, color);
        canvas_.fill_rect({rect.x, rect.y + width, width, middle}, color);
    }

    // draw_text stays at PaintSink's no-op on purpose: glyphs are excluded from these goldens by
    // design (the CPU canvas has no shaper here), so only the figure's geometry is pinned.
private:
    rendering::software::CpuCanvas& canvas_;
};

std::expected<CompiledFlowFigure, FlowFigureError> build_figure() {
    FlowFigureBuilder builder;
    builder.set_size({kWidth, kHeight});
    builder.set_hold(kHold);

    const auto n1 = builder.add_node(FlowNodeSpec{.box = {10.0F, 78.0F, 70.0F, 34.0F},
                                                  .label = "Feed",
                                                  .corner_radius = {},
                                                  .fill = {},
                                                  .border = {},
                                                  .label_color = {}});
    const auto n2 = builder.add_node(FlowNodeSpec{.box = {150.0F, 40.0F, 70.0F, 34.0F},
                                                  .label = "Hop",
                                                  .corner_radius = {},
                                                  .fill = {},
                                                  .border = {},
                                                  .label_color = {}});
    const auto n3 = builder.add_node(FlowNodeSpec{.box = {150.0F, 130.0F, 70.0F, 34.0F},
                                                  .label = "Check",
                                                  .corner_radius = {},
                                                  .fill = {},
                                                  .border = {},
                                                  .label_color = {}});
    const auto n4 = builder.add_node(FlowNodeSpec{.box = {290.0F, 78.0F, 70.0F, 34.0F},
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
                                .placement = ui::figure::FlowCuePlacement::Above,
                                .window = {0.8, 2.0},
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

std::vector<std::uint8_t> frame(CompiledFlowFigure& figure, double t) {
    figure.timeline.seek(t);
    rendering::software::CpuCanvas canvas(kWidth, kHeight);
    canvas.clear(rhi::rgba8(18, 22, 30));
    CanvasSink sink(canvas);
    paint_flow_figure(figure, figure.timeline,
                      {0.0f, 0.0f, static_cast<float>(kWidth), static_cast<float>(kHeight)}, 1.0f,
                      sink);
    const auto pixels = canvas.pixels();
    return std::vector<std::uint8_t>(pixels.begin(), pixels.end());
}

bool check_golden(const std::string& name, const std::vector<std::uint8_t>& pixels) {
    const std::filesystem::path baseline =
        std::filesystem::path(TESSERA_FLOW_FIGURE_GOLDEN_DIR) / (name + ".png");
    if (update_goldens) {
        std::error_code error;
        std::filesystem::create_directories(baseline.parent_path(), error);
        const int wrote = stbi_write_png(baseline.string().c_str(), static_cast<int>(kWidth),
                                         static_cast<int>(kHeight), 4, pixels.data(),
                                         static_cast<int>(kWidth) * 4);
        testing::out() << "flow-figure-golden: wrote " << baseline.string() << "\n";
        return expect(wrote != 0, "baseline written");
    }
    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc* decoded =
        stbi_load(baseline.string().c_str(), &width, &height, &channels, STBI_rgb_alpha);
    if (decoded == nullptr) {
        return expect(false, ("cannot read baseline " + baseline.string()).c_str());
    }
    const std::vector<std::uint8_t> expected(
        decoded, decoded + static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    stbi_image_free(decoded);
    const auto diff = rendering::golden::compare_rgba(
        {kWidth, kHeight}, pixels,
        {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)}, expected, 0);
    return expect(diff.mismatched == 0 && !diff.size_mismatch,
                  (name + " matches the baseline bit-exactly").c_str());
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--update-goldens") {
            update_goldens = true;
        }
    }
    auto built = build_figure();
    if (!built) {
        testing::err() << "flow-figure-golden: build failed: " << built.error().message << "\n";
        return 1;
    }
    CompiledFlowFigure figure = std::move(*built);

    const auto start = frame(figure, 0.0);
    expect(frame(figure, 0.0) == start, "two runs at the same time produce identical bytes");
    const auto middle = frame(figure, 1.5);
    expect(middle != start, "frame_1500 differs from frame_0000");

    // At the end every task dot rests on its final step's node centre.
    const double duration = figure.timeline.duration();
    figure.timeline.seek(duration);
    const auto a_end = flow_task_point(figure, figure.tasks[0], figure.timeline);
    const auto b_end = flow_task_point(figure, figure.tasks[1], figure.timeline);
    expect(a_end.x == 325.0F && a_end.y == 95.0F, "task A rests on the Done node");
    expect(b_end.x == 185.0F && b_end.y == 147.0F, "task B rests on the Check node");

    const bool ok = check_golden("frame_0000", start) && check_golden("frame_1500", middle) &&
                    check_golden("frame_end", frame(figure, duration));
    return ok && failures == 0 ? 0 : 1;
}
