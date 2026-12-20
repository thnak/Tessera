// SPDX-License-Identifier: MIT
//
// Background layer geometry in the paint pass (issue #1883 slice 5): `background-size`,
// `background-position` and `background-repeat` decide where each `background-image` layer's
// gradient is drawn inside the border box. The stream is checked against hand-computed tiles
// (placement, the meter's 100% x 66px bottom layer, repeat/space/round, layer cycling, the tile
// cap, the box clip and the rounded clip), and the deterministic CPU canvas checks the same
// geometry in pixels: a tiled grid, rounded corners cutting a tile, and the meter's fixed tile
// height under a taller box.

#include "cpu_paint_sink.hpp"
#include "tessera/foundation/value/sampled_paint_values.hpp"
#include "tessera/rendering/software/cpu_canvas.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/frame_interpolation.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/values/layer_geometry_parse.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using tessera::poc::batched2d::CpuPaintSink;
using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Rect;
using tessera::rendering::software::CpuCanvas;
using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::frame::InterpolationPaintView;
using tessera::ui::frame::PaintSamples;
using tessera::ui::paint::GradientDraw;
using tessera::ui::paint::paint_scene;
using tessera::ui::paint::PaintContext;
using tessera::ui::paint::PaintSink;
using tessera::ui::paint::PaintStats;
using tessera::ui::paint::RadialGradientDraw;
using tessera::ui::paint::RoundedClip;
using tessera::ui::paint::StyleProvider;
using tessera::ui::style::compile_stylesheet;
using tessera::ui::style::CompiledStyleSheet;
using tessera::ui::style::ComputedStyle;
using tessera::ui::style::StyleNode;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "paint_background_geometry: " << message << "\n";
    }
    return condition;
}

bool near(float lhs, float rhs) {
    return std::fabs(lhs - rhs) < 0.01f;
}

class StubStyles final : public StyleProvider {
public:
    void set(NodeId id, ComputedStyle style) {
        styles_[id] = std::move(style);
    }
    ComputedStyle compute(const Node& node) override {
        const auto found = styles_.find(node.id());
        return found == styles_.end() ? ComputedStyle{} : found->second;
    }

private:
    std::map<NodeId, ComputedStyle> styles_;
};

ComputedStyle styled(std::initializer_list<std::pair<const char*, const char*>> values) {
    ComputedStyle style;
    for (const auto& [property, value] : values) {
        style.set(property, value);
    }
    return style;
}

std::string number(float value) {
    return std::to_string(std::lround(value));
}

// Logs gradient rects, clips and the last gradient's stop offsets.
class LogSink final : public PaintSink {
public:
    void fill_rect(const Rect&, const Color&) override {}
    void fill_rounded_rect(const Rect&, const Color&, float) override {}
    void fill_linear_gradient(const GradientDraw& draw) override {
        log.push_back("grad(" + number(draw.rect.x) + "," + number(draw.rect.y) + "," +
                      number(draw.rect.width) + "," + number(draw.rect.height) + ")a" +
                      number(draw.stops[0].color.a * 100.0f) + "-" +
                      number(draw.stops[draw.stop_count - 1].color.a * 100.0f));
        first_stop = draw.stops[0].offset;
        last_stop = draw.stops[draw.stop_count - 1].offset;
    }
    void fill_radial_gradient(const RadialGradientDraw& draw) override {
        log.push_back("rgrad(" + number(draw.rect.x) + "," + number(draw.rect.y) + "," +
                      number(draw.rect.width) + "," + number(draw.rect.height) + ")");
    }
    void push_clip(const RoundedClip& clip) override {
        log.push_back("clip(" + number(clip.rect.x) + "," + number(clip.rect.y) + "," +
                      number(clip.rect.width) + "," + number(clip.rect.height) + ")");
    }
    void pop_clip() override {
        log.push_back("unclip");
    }
    float first_stop = 0.0f;
    float last_stop = 0.0f;
    std::vector<std::string> log;
};

using Log = std::vector<std::string>;

struct Painted {
    Log log;
    PaintStats stats;
    float first_stop = 0.0f;
    float last_stop = 0.0f;
};

Painted paint_style(const Rect& bounds, ComputedStyle style) {
    Node root{1};
    root.set_bounds({0.0f, 0.0f, 200.0f, 200.0f});
    auto node = std::make_unique<Node>(2);
    node->set_bounds(bounds);
    root.add_child(std::move(node));
    StubStyles styles;
    styles.set(2, std::move(style));
    LogSink sink;
    Painted painted;
    painted.stats = paint_scene(root, styles, sink);
    painted.log = std::move(sink.log);
    painted.first_stop = sink.first_stop;
    painted.last_stop = sink.last_stop;
    return painted;
}

Painted paint_box(const Rect& bounds,
                  std::initializer_list<std::pair<const char*, const char*>> geometry) {
    ComputedStyle style;
    for (const auto& [property, value] : geometry) {
        style.set(property, value);
    }
    return paint_style(bounds, std::move(style));
}

bool dump(const Log& log) {
    for (const auto& entry : log) {
        tessera::testing::err() << "  " << entry;
    }
    tessera::testing::err() << "\n";
    return false;
}

bool check(const char* message, const Log& got, const Log& want) {
    return got == want || (expect(false, message), dump(got));
}

constexpr const char* kRamp = "linear-gradient(90deg, #000000, #ffffff)";
constexpr const char* kVertical = "linear-gradient(0deg, #000000, #ffffff)";

bool initial_geometry_keeps_the_full_box() {
    bool ok = check("no geometry paints one full-box gradient",
                    paint_box({10, 10, 60, 60}, {{"background-image", kRamp}}).log,
                    {"grad(10,10,60,60)a100-100"});
    ok = check("an explicit initial geometry is the same fast path",
               paint_box({10, 10, 60, 60}, {{"background-image", kRamp},
                                            {"background-size", "auto"},
                                            {"background-position", "0% 0%"},
                                            {"background-repeat", "repeat"}})
                   .log,
               {"grad(10,10,60,60)a100-100"}) &&
         ok;
    ok = check("an unparsable geometry falls back to the initial one",
               paint_box({10, 10, 60, 60},
                         {{"background-image", kRamp}, {"background-size", "nonsense"}})
                   .log,
               {"grad(10,10,60,60)a100-100"}) &&
         ok;
    return ok;
}

bool meter_tile_is_fixed_to_the_column() {
    // The instrument-mock meter: a 60x100 box with a 100% x 66px layer at its bottom. No-repeat
    // puts one 66px tile at the bottom (y = 10 + 100 - 66 = 44); the default repeat also tiles a
    // second copy above it, cut to the box.
    const auto no_repeat = paint_box({10, 10, 60, 100}, {{"background-image", kVertical},
                                                         {"background-size", "100% 66px"},
                                                         {"background-position", "bottom"},
                                                         {"background-repeat", "no-repeat"}});
    bool ok = check("the meter's bottom layer is one 66px tile", no_repeat.log,
                    {"grad(10,44,60,66)a100-100"});
    ok = check("repeat adds the tile above and cuts it to the box",
               paint_box({10, 10, 60, 100}, {{"background-image", kVertical},
                                             {"background-size", "100% 66px"},
                                             {"background-position", "bottom"}})
                   .log,
               {"clip(10,10,60,100)", "grad(10,-22,60,66)a100-100", "grad(10,44,60,66)a100-100",
                "unclip"}) &&
         ok;
    // A px stop resolves against the 66px tile, not the 100px box: 66px becomes the whole line.
    const float expected_top = 1.0f;
    ok = expect(near(no_repeat.first_stop, 0.0f) && near(no_repeat.last_stop, expected_top),
                "a px stop is measured on the tile's gradient line") &&
         ok;
    // The box grows to 140px: the tile stays 66px and moves with `bottom` to y = 10 + 74.
    ok = check("a taller box moves the fixed tile without stretching it",
               paint_box({10, 10, 60, 140}, {{"background-image", kVertical},
                                             {"background-size", "100% 66px"},
                                             {"background-position", "bottom"},
                                             {"background-repeat", "no-repeat"}})
                   .log,
               {"grad(10,84,60,66)a100-100"}) &&
         ok;
    return ok;
}

bool repeat_forms_tile_the_box() {
    return check("a 30px tile repeats into a 2x2 grid, row-major",
                 paint_box({10, 10, 60, 60},
                           {{"background-image", kRamp}, {"background-size", "30px 30px"}})
                     .log,
                 {"grad(10,10,30,30)a100-100", "grad(40,10,30,30)a100-100",
                  "grad(10,40,30,30)a100-100", "grad(40,40,30,30)a100-100"}) &&
           check("no-repeat puts the tile at the centred position",
                 paint_box({10, 10, 60, 60}, {{"background-image", kRamp},
                                              {"background-size", "30px 20px"},
                                              {"background-position", "center"},
                                              {"background-repeat", "no-repeat"}})
                     .log,
                 {"grad(25,30,30,20)a100-100"}) &&
           check("space shares the leftover space between whole tiles",
                 paint_box({10, 10, 60, 60}, {{"background-image", kRamp},
                                              {"background-size", "25px 60px"},
                                              {"background-repeat", "space no-repeat"}})
                     .log,
                 {"grad(10,10,25,60)a100-100", "grad(45,10,25,60)a100-100"}) &&
           check("round rescales the tile so a whole number fits",
                 paint_box({10, 10, 60, 60}, {{"background-image", kRamp},
                                              {"background-size", "25px 60px"},
                                              {"background-repeat", "round no-repeat"}})
                     .log,
                 {"grad(10,10,30,60)a100-100", "grad(40,10,30,60)a100-100"});
}

bool layers_cycle_their_geometry() {
    const char* const two = "linear-gradient(#000, #fff), linear-gradient(#fff, #000)";
    return check("per-layer geometry follows the image layer order",
                 paint_box({10, 10, 60, 60}, {{"background-image", two},
                                              {"background-size", "20px 20px, 40px 40px"},
                                              {"background-repeat", "no-repeat"}})
                     .log,
                 {"grad(10,10,40,40)a100-100", "grad(10,10,20,20)a100-100"}) &&
           check("a short geometry list repeats cyclically over the layers",
                 paint_box({10, 10, 60, 60}, {{"background-image", two},
                                              {"background-size", "20px 20px"},
                                              {"background-repeat", "no-repeat"}})
                     .log,
                 {"grad(10,10,20,20)a100-100", "grad(10,10,20,20)a100-100"}) &&
           check("a `none` image layer skips its own geometry without shifting the rest",
                 paint_box({10, 10, 60, 60},
                           {{"background-image", "none, linear-gradient(#000, #fff)"},
                            {"background-size", "20px 20px, 40px 40px"},
                            {"background-repeat", "no-repeat"}})
                     .log,
                 {"grad(10,10,40,40)a100-100"});
}

bool too_many_tiles_draw_the_first_ones() {
    const Painted many =
        paint_box({10, 10, 60, 60}, {{"background-image", kRamp}, {"background-size", "1px 1px"}});
    bool ok = expect(many.log.size() == 256, "a repeat past the cap draws the first 256 tiles");
    ok = expect(!many.log.empty() && many.log.front() == "grad(10,10,1,1)a100-100" &&
                    many.log[59] == "grad(69,10,1,1)a100-100" &&
                    many.log[60] == "grad(10,11,1,1)a100-100" &&
                    many.log.back() == "grad(25,14,1,1)a100-100",
                "in row-major order") &&
         ok;
    ok = expect(many.stats.background_layers_truncated == 1, "and the cut is counted") && ok;
    const Painted fitting = paint_box(
        {10, 10, 60, 60}, {{"background-image", kRamp}, {"background-size", "30px 30px"}});
    ok = expect(fitting.stats.background_layers_truncated == 0,
                "a repeat that fits is not counted") &&
         ok;
    return check("a zero-size tile draws nothing",
                 paint_box({10, 10, 60, 60},
                           {{"background-image", kRamp}, {"background-size", "0px 10px"}})
                     .log,
                 {}) &&
           ok;
}

bool interpolation_overlay_geometry_reaches_paint() {
    Node root{1};
    root.set_bounds({0.0f, 0.0f, 200.0f, 200.0f});
    auto node = std::make_unique<Node>(2);
    node->set_bounds({10.0f, 10.0f, 60.0f, 100.0f});
    root.add_child(std::move(node));
    StubStyles styles;
    styles.set(2, styled({{"background-image", kVertical}}));
    PaintSamples samples;
    {
        auto overlaid = tessera::ui::style::SampledPaintValues{};
        overlaid.background_size = tessera::ui::style::parse_layer_size_list("100% 66px");
        overlaid.background_position = tessera::ui::style::parse_layer_position_list("bottom");
        overlaid.background_repeat = tessera::ui::style::parse_layer_repeat_list("no-repeat");
        samples[2].paint =
            std::make_shared<const tessera::ui::style::SampledPaintValues>(std::move(overlaid));
    }
    const InterpolationPaintView view(&samples);
    PaintContext context;
    context.view = &view;
    LogSink sink;
    (void)paint_scene(root, styles, sink, context);
    return check("an interpolated geometry sample reaches the paint tiler", sink.log,
                 {"grad(10,44,60,66)a100-100"});
}

bool compiled_aggregate_geometry_paints() {
    const CompiledStyleSheet sheet = compile_stylesheet(
        ".x { background-image: linear-gradient(0deg, #000000, #ffffff); "
        "background-size: 100% 66px; background-position: bottom; background-repeat: no-repeat; }");
    StyleNode node;
    node.set_tag("view");
    node.set_class_text("x");
    ComputedStyle style = sheet.compute(node, nullptr);
    const Painted painted = paint_style({10, 10, 60, 100}, std::move(style));
    return check("a compiled style's typed geometry reaches paint", painted.log,
                 {"grad(10,44,60,66)a100-100"}) &&
           expect(near(painted.last_stop, 1.0f), "and its px stop resolves against the tile");
}

bool compiled_grille_lattice_paints() {
    // The instrument-mock grille (issue #1885, #1883): a radial dot lattice placed `5px 5px` and
    // sized `7px 7px` over a full-box gradient. `background-position`/`-size` exist and reach
    // paint, so the lattice is a real layer, not the named gap it was when the sample dropped it.
    const CompiledStyleSheet sheet = compile_stylesheet(
        ".g { background: radial-gradient(circle, #ffffff 1px, transparent 2px) 5px 5px / 7px 7px, "
        "linear-gradient(90deg, #000000, #ffffff); }");
    StyleNode node;
    node.set_tag("view");
    node.set_class_text("g");
    ComputedStyle style = sheet.compute(node, nullptr);
    const Painted painted = paint_style({0, 0, 21, 21}, std::move(style));

    int radial = 0;
    int linear = 0;
    int clips = 0;
    bool tiles_are_seven = true;
    for (const auto& entry : painted.log) {
        if (entry.starts_with("rgrad(")) {
            ++radial;
            tiles_are_seven = tiles_are_seven && entry.ends_with(",7,7)");
        } else if (entry.starts_with("grad(")) {
            ++linear;
        } else if (entry.starts_with("clip(")) {
            ++clips;
        }
    }
    bool ok = expect(linear == 1, "the full-box gradient layer still paints") &&
              expect(radial == 16, "the 7px lattice tiles the 21px box four by four") &&
              expect(tiles_are_seven, "every lattice tile is 7x7") &&
              expect(clips == 1, "a lattice that reaches past the box is cut with one clip") &&
              expect(!painted.log.empty() && painted.log.front() == "grad(0,0,21,21)a100-100" &&
                         painted.log[1] == "clip(0,0,21,21)",
                     "the gradient paints first, then the positioned lattice");
    return ok;
}

std::array<int, 3> rgb(const CpuCanvas& canvas, std::uint32_t x, std::uint32_t y) {
    const std::size_t at = (static_cast<std::size_t>(y) * canvas.width() + x) * 4;
    return {canvas.pixels()[at], canvas.pixels()[at + 1], canvas.pixels()[at + 2]};
}

bool is_color(const std::array<int, 3>& got, int r, int g, int b) {
    const auto near_channel = [](int lhs, int rhs) { return lhs >= rhs - 3 && lhs <= rhs + 3; };
    return near_channel(got[0], r) && near_channel(got[1], g) && near_channel(got[2], b);
}

struct CpuScene {
    Node root{1};
    StubStyles styles;
    CpuCanvas canvas{80, 120};

    CpuScene(const Rect& bounds,
             std::initializer_list<std::pair<const char*, const char*>> properties,
             bool rounded = false, std::uint32_t width = 80, std::uint32_t height = 120)
        : canvas(width, height) {
        root.set_bounds(
            {0.0f, 0.0f, static_cast<float>(canvas.width()), static_cast<float>(canvas.height())});
        styles.set(1, styled({{"background-color", "#000000"}}));
        auto node = std::make_unique<Node>(2);
        node->set_bounds(bounds);
        root.add_child(std::move(node));
        ComputedStyle style;
        for (const auto& [property, value] : properties) {
            style.set(property, value);
        }
        if (rounded) {
            for (const char* corner : {"border-top-left-radius", "border-top-right-radius",
                                       "border-bottom-right-radius", "border-bottom-left-radius"}) {
                style.set(corner, "20px");
            }
        }
        styles.set(2, std::move(style));
    }

    PaintStats render() {
        canvas.clear(Color{0.0f, 0.0f, 0.0f, 1.0f});
        CpuPaintSink sink(canvas);
        return paint_scene(root, styles, sink);
    }
};

bool cpu_meter_pixel_ramp() {
    CpuScene scene({10.0f, 10.0f, 60.0f, 100.0f},
                   {{"background-image", "linear-gradient(0deg, #ff0000 0px, #0000ff 66px)"},
                    {"background-size", "100% 66px"},
                    {"background-position", "bottom"},
                    {"background-repeat", "no-repeat"}});
    scene.render();
    // Above the tile is the page; inside it the ramp runs bottom (red) to top (blue).
    return expect(is_color(rgb(scene.canvas, 40, 30), 0, 0, 0),
                  "the area above the tile is the page") &&
           expect(rgb(scene.canvas, 40, 101)[0] > rgb(scene.canvas, 40, 101)[2],
                  "near the bottom the ramp is red") &&
           expect(rgb(scene.canvas, 40, 49)[2] > rgb(scene.canvas, 40, 49)[0],
                  "near the tile top the ramp is blue");
}

bool cpu_grid_boundaries_repeat() {
    CpuScene scene({0.0f, 0.0f, 80.0f, 80.0f},
                   {{"background-image", "linear-gradient(90deg, #ff0000, #0000ff)"},
                    {"background-size", "25% 25%"},
                    {"background-position", "0 0"}},
                   false, 80, 80);
    scene.render();
    // Each 20x20 tile restarts red at its left edge and ends blue at its right edge, on every row.
    bool ok = expect(rgb(scene.canvas, 19, 5)[2] > rgb(scene.canvas, 19, 5)[0],
                     "the first tile's right edge is blue") &&
              expect(rgb(scene.canvas, 20, 5)[0] > rgb(scene.canvas, 20, 5)[2],
                     "the next tile restarts red") &&
              expect(rgb(scene.canvas, 39, 25)[2] > rgb(scene.canvas, 39, 25)[0],
                     "the row boundary also restarts the tile") &&
              expect(rgb(scene.canvas, 40, 45)[0] > rgb(scene.canvas, 40, 45)[2],
                     "and a later grid cell still paints") &&
              expect(rgb(scene.canvas, 79, 79)[2] > rgb(scene.canvas, 79, 79)[0],
                     "the last tile reaches the box's far corner");
    return ok;
}

bool cpu_rounded_clip_cuts_the_tile() {
    CpuScene scene({10.0f, 10.0f, 60.0f, 60.0f},
                   {{"background-image", "linear-gradient(90deg, #ff0000, #ff0000)"},
                    {"background-size", "50% 50%"},
                    {"background-position", "right bottom"},
                    {"background-repeat", "no-repeat"}},
                   true, 80, 80);
    scene.render();
    // The tile covers the bottom-right 30x30, but the 20px radius cuts its outer corner: pixel
    // (69,69) is outside the arc and keeps the page; (59,59) is inside both and is red.
    return expect(is_color(rgb(scene.canvas, 69, 69), 0, 0, 0),
                  "the rounded corner cuts the tile") &&
           expect(is_color(rgb(scene.canvas, 59, 59), 255, 0, 0), "inside the arc the tile paints");
}

} // namespace

int main() {
    bool ok = true;
    ok = initial_geometry_keeps_the_full_box() && ok;
    ok = meter_tile_is_fixed_to_the_column() && ok;
    ok = repeat_forms_tile_the_box() && ok;
    ok = layers_cycle_their_geometry() && ok;
    ok = too_many_tiles_draw_the_first_ones() && ok;
    ok = interpolation_overlay_geometry_reaches_paint() && ok;
    ok = compiled_aggregate_geometry_paints() && ok;
    ok = compiled_grille_lattice_paints() && ok;
    ok = cpu_meter_pixel_ramp() && ok;
    ok = cpu_grid_boundaries_repeat() && ok;
    ok = cpu_rounded_clip_cuts_the_tile() && ok;
    if (!ok) {
        tessera::testing::err() << "paint_background_geometry: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "paint_background_geometry: ok\n";
    return 0;
}
