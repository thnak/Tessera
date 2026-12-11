// SPDX-License-Identifier: MIT

// ADR-135 codegen: a `<FlowFigure>` is data, so codegen emits `FlowFigureBuilder` calls in
// `build_flow_figure_<k>()` instead of scene nodes. This test runs the real front end (parse,
// analyse, lower) over a tiny figure (two nodes, one edge, one task with two steps, one cue) and
// pins the emitted source: the builder calls in order, the numeric ids the string ids map to by
// declaration order, the Rect/TimeRange literals, and `play()` on the figure's player.
//
// The generated header is not compiled here. The compiled-versus-evaluated lane of the Stage
// element (codegen_stage_emit + codegen_stage_runtime_tests) is the pattern for a later slice; this
// test pins the emitted text the runtime test would consume.

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/jsx/hook_expansion.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"
#include "tessera/testing/err_stream.hpp"

#include <expected>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace codegen = tessera::compiler::codegen;
namespace ir = tessera::compiler::ir;
namespace jsx = tessera::compiler::jsx;
namespace lowering = tessera::compiler::lowering;
namespace rules = tessera::compiler::rules;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

std::size_t occurrences(const std::string& text, std::string_view needle) {
    std::size_t count = 0;
    for (std::size_t at = text.find(needle); at != std::string::npos;
         at = text.find(needle, at + needle.size())) {
        ++count;
    }
    return count;
}

// `first` occurs before `second` (and both are present).
bool before(const std::string& text, std::string_view first, std::string_view second) {
    const std::size_t first_at = text.find(first);
    const std::size_t second_at = text.find(second);
    return first_at != std::string::npos && second_at != std::string::npos && first_at < second_at;
}

constexpr const char* kSource =
    "export function Figure() {\n"
    "  return (\n"
    "    <View>\n"
    "      <FlowFigure width={320} height={200} hold={0.5} duration={4}>\n"
    "        <FlowNode id=\"a\" x={10} y={20} width={60} height={30} label=\"In\" />\n"
    "        <FlowNode id=\"b\" x={140} y={20} width={60} height={30} label=\"Out\" />\n"
    "        <FlowEdge from=\"a\" to=\"b\" route=\"straight\" />\n"
    "        <FlowTask label=\"job\" start={0.25}>\n"
    "          <FlowStep at=\"a\" hold={0.2} />\n"
    "          <FlowStep at=\"b\" travel={0.4} />\n"
    "        </FlowTask>\n"
    "        <FlowCue target=\"b\" text=\"Done\" begin={1} end={2} placement=\"below\" />\n"
    "      </FlowFigure>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

// A figure whose single edge carries an id and whose step names it through `via`. It is separate
// from kSource so the numbering and leg deriving of the existing fixture stay untouched.
constexpr const char* kViaSource =
    "export function Figure() {\n"
    "  return (\n"
    "    <View>\n"
    "      <FlowFigure width={320} height={200}>\n"
    "        <FlowNode id=\"a\" x={10} y={20} width={60} height={30} image=\"hero.png\" "
    "pattern=\"tiles.png\" patternSize={24} />\n"
    "        <FlowNode id=\"b\" x={140} y={20} width={60} height={30} vector=\"icon.svg\" />\n"
    "        <FlowEdge id=\"main\" from=\"a\" to=\"b\" route=\"straight\" />\n"
    "        <FlowTask label=\"job\">\n"
    "          <FlowStep at=\"a\" hold={0.2} via=\"main\" />\n"
    "          <FlowStep at=\"b\" travel={0.4} />\n"
    "        </FlowTask>\n"
    "      </FlowFigure>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

// A figure whose nodes carry gradient fills: one linear with an angle and an alpha stop, one
// radial with centre and radii. Kept apart from kSource so its numbering stays independent.
constexpr const char* kGradientSource =
    "export function Figure() {\n"
    "  return (\n"
    "    <View>\n"
    "      <FlowFigure width={320} height={200}>\n"
    "        <FlowNode id=\"a\" x={10} y={20} width={60} height={30} gradient=\"linear\" "
    "angle={45} stops=\"0:#ff0000,1:#0000ff80\" />\n"
    "        <FlowNode id=\"b\" x={140} y={20} width={60} height={30} gradient=\"radial\" "
    "cx={0.25} stops=\"0:#ffffff\" />\n"
    "      </FlowFigure>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

// A figure whose only edge takes the curved route (ADR-135 slice 16).
constexpr const char* kCurvedSource =
    "export function Figure() {\n"
    "  return (\n"
    "    <View>\n"
    "      <FlowFigure width={320} height={200}>\n"
    "        <FlowNode id=\"a\" x={10} y={20} width={60} height={30} />\n"
    "        <FlowNode id=\"b\" x={140} y={60} width={60} height={30} />\n"
    "        <FlowEdge from=\"a\" to=\"b\" route=\"curved\" dashOn={8} dashOff={4} />\n"
    "      </FlowFigure>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

// A figure whose only edge smooths through authored waypoints (ADR-135 slice 25).
constexpr const char* kSmoothSource =
    "export function Figure() {\n"
    "  return (\n"
    "    <View>\n"
    "      <FlowFigure width={320} height={200}>\n"
    "        <FlowNode id=\"a\" x={10} y={20} width={60} height={30} />\n"
    "        <FlowNode id=\"b\" x={140} y={60} width={60} height={30} />\n"
    "        <FlowEdge from=\"a\" to=\"b\" route=\"smooth\" "
    "waypoints=\"40,35 75,10.5 110,35\" />\n"
    "      </FlowFigure>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

// Same fixture with a `via` that names no edge, so codegen must reject it rather than emit a step
// that silently falls back to the derived edge.
constexpr const char* kUnknownViaSource =
    "export function Figure() {\n"
    "  return (\n"
    "    <View>\n"
    "      <FlowFigure width={320} height={200}>\n"
    "        <FlowNode id=\"a\" x={10} y={20} width={60} height={30} />\n"
    "        <FlowNode id=\"b\" x={140} y={20} width={60} height={30} />\n"
    "        <FlowEdge from=\"a\" to=\"b\" />\n"
    "        <FlowTask label=\"job\">\n"
    "          <FlowStep at=\"a\" via=\"missing\" />\n"
    "        </FlowTask>\n"
    "      </FlowFigure>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

// Runs the real front end (parse, analyse, lower) then codegen over `source`. A failure before
// codegen is returned as a one-entry error so the negative tests have a single result shape.
codegen::CodegenResult generate_from(std::string_view source) {
    const std::string text(source);
    const jsx::ModuleParseResult parsed = jsx::parse_module(text);
    const jsx::SourceMap map(text);
    jsx::DiagnosticSink sink(map, jsx::Limits{});
    check(parsed.ok(), "the fixture parses");
    if (!parsed.ok()) {
        return std::unexpected(codegen::CodegenErrors{"the fixture did not parse"});
    }
    const jsx::ExpansionMetrics metrics =
        jsx::expand_custom_hooks(*parsed.root, map, jsx::FrontEndOptions{}, sink);
    const rules::AnalyzedModule analyzed =
        rules::analyze_module(*parsed.root, map, jsx::Limits{}, nullptr, &metrics.call_sites);
    check(!analyzed.has_errors(), "the fixture analyses");
    if (analyzed.has_errors()) {
        return std::unexpected(codegen::CodegenErrors{"the fixture did not analyse"});
    }
    const std::vector<lowering::ModuleSource> sources{
        lowering::ModuleSource{"ui/Figure.tsx", parsed.root.get(), &analyzed, &map}};
    lowering::ModuleLoweringResult lowered = lowering::lower_project(sources, "demo");
    check(lowered.has_value(), "the fixture lowers");
    if (!lowered) {
        return std::unexpected(codegen::CodegenErrors{"the fixture did not lower"});
    }
    ir::IrModule module;
    module.name = lowered->name;
    module.components = std::move(lowered->components);
    module.bindings = std::move(lowered->bindings);
    module.stylesheets = std::move(lowered->stylesheets);
    module.types = std::move(lowered->types);
    module.stores = std::move(lowered->stores);
    return codegen::generate(module);
}

std::string generated_header(std::string_view source) {
    const codegen::CodegenResult generated = generate_from(source);
    check(generated.has_value(), "codegen accepts the fixture");
    if (!generated) {
        tessera::testing::err() << "codegen: " << generated.error().front() << "\n";
        return {};
    }
    for (const codegen::GeneratedFile& file : *generated) {
        if (file.path.ends_with(".g.hpp")) {
            return file.text;
        }
    }
    return {};
}

void test_builder_calls_in_order() {
    const std::string text = generated_header(kSource);
    check(!text.empty(), "a generated header was produced");

    check(contains(text, "builder.set_size(tessera::rendering::rhi::Extent2D{320U, 200U});"),
          "the authored size is a set_size call");
    check(contains(text, "builder.set_duration(4.0);"), "duration reaches the builder");
    check(contains(text, "builder.set_hold(0.5);"), "hold reaches the builder");

    // String ids map to numeric ids by Node declaration order from 1.
    check(contains(text,
                   "tessera::ui::figure::FlowNodeSpec{.id = 1U, .box = "
                   "tessera::rendering::rhi::Rect{10.0F, 20.0F, 60.0F, 30.0F}, .label = \"In\"}"),
          "node 1 keeps its box and label in field order");
    check(contains(text, "tessera::ui::figure::FlowNodeSpec{.id = 2U"), "the second node is id 2");
    check(contains(text, ".from = flow_node_1, .to = flow_node_2, .route = "
                         "tessera::ui::figure::FlowRouteKind::Straight"),
          "the edge resolves both string ids");
    check(contains(text, ".at = flow_node_1, .hold = 0.2"), "the first step dwells at node 1");
    check(contains(text, ".at = flow_node_2, .travel = 0.4"), "the second step travels to node 2");
    check(contains(text, ".label = \"job\""), "the task label reaches the builder");
    check(contains(text, ".steps = {"), "the steps are one initializer list");
    check(contains(text, ".start = 0.25"), "the task start reaches the builder");
    check(contains(text, ".target = flow_node_2, .placement = "
                         "tessera::ui::figure::FlowCuePlacement::Below, .window = "
                         "tessera::ui::animation::TimeRange{1.0, 2.0}, .text = \"Done\""),
          "the cue resolves its target and keeps its window and text");

    check(before(text, "builder.set_size(", "builder.add_node("),
          "the size is set before the nodes");
    check(before(text, "builder.add_node(", "builder.add_edge("), "the nodes precede the edges");
    check(before(text, "builder.add_edge(", "builder.add_task("), "the edge precedes the task");
    check(before(text, "builder.add_task(", "builder.add_cue("), "the task precedes the cue");
    check(before(text, "builder.add_cue(", "builder.build()"), "the cue precedes build()");

    check(contains(text, "flow_figure_0_player_.play();"), "the player starts playing");
    check(contains(text, "flow_figure_0_built_ = true;"), "the one-shot guard is armed");
    // Once in the class declaration, once in build()'s body.
    check(occurrences(text, "build_flow_figure_0();") >= 2,
          "build() compiles the figure through the generated declaration");
    check(contains(text, "[[nodiscard]] const tessera::ui::figure::CompiledFlowFigure& "
                         "flow_figure_0() const"),
          "the compiled figure has an accessor");
    check(contains(text, "[[nodiscard]] tessera::ui::animation::TimelinePlayer& "
                         "flow_figure_0_player()"),
          "the player has an accessor");
    check(contains(text, "[[nodiscard]] const tessera::ui::figure::FlowFigureError& "
                         "flow_figure_0_error() const"),
          "the build error has an accessor");
}

void test_via_resolves_edge_id() {
    const std::string text = generated_header(kViaSource);
    check(!text.empty(), "a generated header was produced for the via fixture");

    // Every add_edge captures the returned id, so a Step can name it.
    check(contains(text, "[[maybe_unused]] const tessera::ui::figure::FlowEdgeId flow_edge_1 = "
                         "builder.add_edge(tessera::ui::figure::FlowEdgeSpec{.from = flow_node_1, "
                         ".to = flow_node_2, .route = "
                         "tessera::ui::figure::FlowRouteKind::Straight});"),
          "the edge is captured into flow_edge_1");
    check(contains(text, ".at = flow_node_1, .hold = 0.2, .via = flow_edge_1"),
          "via resolves to the edge variable in field order");
    // The old skip path wrote a remark into the generated source; it must be gone.
    check(!contains(text, "not resolved"), "no unresolved-via comment is emitted");
    check(contains(text, ".image_asset = \"hero.png\""), "the node image prop is emitted");
    check(contains(text, ".vector_asset = \"icon.svg\""), "the node vector prop is emitted");
    check(contains(text, ".pattern_asset = \"tiles.png\""), "the node pattern prop is emitted");
    check(contains(text, ".pattern_size = 24.0F"), "the node patternSize prop is emitted");
}

void test_gradient_fill_emission() {
    const std::string text = generated_header(kGradientSource);
    check(!text.empty(), "a generated header was produced for the gradient fixture");

    // The linear node: shape, angle and both stops (red opaque, blue at 0x80 alpha), in field
    // order as declared on FlowGradientFill.
    check(contains(text, ".gradient_fill = tessera::ui::figure::FlowGradientFill{.shape = "
                         "tessera::ui::figure::FlowGradientShape::Linear, .angle_degrees = "
                         "45.0F, .stops = {tessera::ui::figure::FlowGradientStop{.offset = 0.0F, "
                         ".color = tessera::rendering::rhi::Color{1.0F, 0.0F, 0.0F, 1.0F}}, "
                         "tessera::ui::figure::FlowGradientStop{.offset = 1.0F, .color = "
                         "tessera::rendering::rhi::Color{0.0F, 0.0F, 1.0F, 0.5019607843137255F}}}"),
          "the linear gradient is emitted with shape, angle and stops");
    // The radial node: only the authored centre emits; the rest stays at runtime defaults.
    check(contains(text, ".gradient_fill = tessera::ui::figure::FlowGradientFill{.shape = "
                         "tessera::ui::figure::FlowGradientShape::Radial, .center_x = 0.25F, "
                         ".stops = {tessera::ui::figure::FlowGradientStop{.offset = 0.0F, "
                         ".color = tessera::rendering::rhi::Color{1.0F, 1.0F, 1.0F, 1.0F}}}"),
          "the radial gradient emits only the authored geometry");
}

void test_curved_route_emission() {
    const std::string text = generated_header(kCurvedSource);
    check(!text.empty(), "a generated header was produced for the curved fixture");
    check(contains(text, ".route = tessera::ui::figure::FlowRouteKind::Curved"),
          "route=\"curved\" emits the Curved kind");
    check(contains(text, ".dash_on = 8.0F"), "dashOn emits .dash_on");
    check(contains(text, ".dash_off = 4.0F"), "dashOff emits .dash_off");
}

void test_smooth_route_emission() {
    const std::string text = generated_header(kSmoothSource);
    check(!text.empty(), "a generated header was produced for the smooth fixture");
    check(contains(text, ".route = tessera::ui::figure::FlowRouteKind::Smooth"),
          "route=\"smooth\" emits the Smooth kind");
    check(contains(text, ".waypoints = {tessera::rendering::path::PointF{40.0F, 35.0F}, "
                         "tessera::rendering::path::PointF{75.0F, 10.5F}, "
                         "tessera::rendering::path::PointF{110.0F, 35.0F}}"),
          "the waypoints literal emits PointF values in order");
}

void test_unknown_via_is_codegen_error() {
    const codegen::CodegenResult result = generate_from(kUnknownViaSource);
    check(!result.has_value(), "codegen rejects an unknown via id");
    if (!result) {
        check(!result.error().empty(), "codegen reports an error");
        const std::string& message = result.error().front();
        check(contains(message, "TESSERA_CODEGEN_FLOWFIGURE"),
              "the error carries the codegen code");
        check(contains(message, "via") && contains(message, "missing"),
              "the error names the unknown via id");
    }
}

} // namespace

int main() {
    test_builder_calls_in_order();
    test_via_resolves_edge_id();
    test_gradient_fill_emission();
    test_curved_route_emission();
    test_smooth_route_emission();
    test_unknown_via_is_codegen_error();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "codegen flow figure tests passed\n";
    return 0;
}
