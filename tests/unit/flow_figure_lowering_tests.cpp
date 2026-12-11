// SPDX-License-Identifier: MIT

// ADR-135: the TSX front end of the declarative motion figure. `<FlowFigure>` lowers to the
// additive IR `FlowFigure` node and each item to a `FlowFigureItem` named by its catalog id;
// literal-only props, the closed item catalog and its containment are front-end diagnostics; the
// IR validates the same shape. Codegen emission is a later slice.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace {

using namespace lowering_module_test;

ir::IrModule into_module(lowering::LoweredModule&& lowered) {
    ir::IrModule module;
    module.name = std::move(lowered.name);
    module.components = std::move(lowered.components);
    module.bindings = std::move(lowered.bindings);
    module.stylesheets = std::move(lowered.stylesheets);
    module.types = std::move(lowered.types);
    return module;
}

std::string validation_codes(ir::IrModule& module) {
    check(tessera::compiler::ids::assign_identity(module, "flow").has_value(),
          "identity assignment succeeds");
    std::string out;
    for (const auto& diagnostic : ir::validate(module)) {
        out += diagnostic.code + ";";
    }
    return out;
}

const ir::Expr* prop(const ir::Node& node, std::string_view name) {
    const auto found = node.props.find(std::string(name));
    return found == node.props.end() ? nullptr : found->second.get();
}

std::string text_prop(const ir::Node& node, std::string_view name) {
    const ir::Expr* value = prop(node, name);
    if (value == nullptr || value->kind != ir::ExprKind::Literal) {
        return {};
    }
    const auto* text = std::get_if<std::string>(&value->literal);
    return text == nullptr ? std::string() : *text;
}

std::optional<double> number_prop(const ir::Node& node, std::string_view name) {
    const ir::Expr* value = prop(node, name);
    if (value == nullptr || value->kind != ir::ExprKind::Literal) {
        return std::nullopt;
    }
    if (const auto* i = std::get_if<std::int64_t>(&value->literal)) {
        return static_cast<double>(*i);
    }
    if (const auto* d = std::get_if<double>(&value->literal)) {
        return *d;
    }
    return std::nullopt;
}

std::string first_error(const std::string& body) {
    const std::string source_text = "export function A() {\n  return " + body + ";\n}\n";
    const auto fixture = parse_file_raw("ui/A.tsx", source_text);
    if (!fixture->parsed.ok()) {
        return "parse:" + (fixture->parsed.diagnostics.empty()
                               ? std::string()
                               : std::string(fixture->parsed.diagnostics.front().code));
    }
    if (fixture->analyzed.has_errors()) {
        return "analysis:" + std::string(fixture->analyzed.diagnostics.front().code);
    }
    auto lowered = lowering::lower_module(fixture->module_source(), "m");
    if (!lowered) {
        return std::string(lowered.error().front().code);
    }
    ir::IrModule module = into_module(std::move(*lowered));
    const std::string codes = validation_codes(module);
    return codes.empty() ? std::string() : codes.substr(0, codes.find(';'));
}

void expect(const std::string& body, const std::string& code, const std::string& why) {
    check_eq(first_error(body), code, why);
}

void test_happy_path() {
    Project project;
    project.add(parse_file("ui/Figure.tsx", R"(
export function A() {
  return (
    <FlowFigure width={320} height={200} hold={2} className="fig">
      <FlowNode id="a" x={10} y={20} width={100} height={40} label="Start" />
      <FlowNode id="b" x={10} y={100} width={100} height={40} />
      <FlowEdge from="a" to="b" route="orthogonal" />
      <FlowTask label="Work" start={0.5}>
        <FlowStep at="a" hold={1} travel={2} via="main" />
        <FlowStep at="b" />
      </FlowTask>
    </FlowFigure>
  );
}
)"));
    auto lowered = project.lower("flow");
    check(lowered.has_value(), "the figure lowers: " + first_message(lowered));
    if (!lowered) {
        return;
    }
    ir::IrModule module = into_module(std::move(*lowered));
    check_eq(validation_codes(module), "", "the lowered module validates");

    const ir::Node& root = module.components.front().root;
    check(root.kind == ir::NodeKind::FlowFigure, "the root is a FlowFigure");
    check_eq(std::string(ir::node_kind_name(root.kind)), "FlowFigure", "the FlowFigure kind name");
    check(root.element.empty(), "the root carries no element id");
    check(number_prop(root, "width").value_or(-1.0) == 320.0, "the root width literal");
    check(number_prop(root, "height").value_or(-1.0) == 200.0, "the root height literal");
    check(number_prop(root, "hold").value_or(-1.0) == 2.0, "the root hold literal");
    check_eq(text_prop(root, "className"), "fig", "a View box prop stays on the root");
    check(root.children.size() == 4, "two nodes, one edge and one task");

    const ir::Node& start = root.children[0];
    check(start.kind == ir::NodeKind::FlowFigureItem, "an item is a FlowFigureItem");
    check_eq(std::string(ir::node_kind_name(start.kind)), "FlowFigureItem", "the item kind name");
    check_eq(start.element, "Node", "the FlowNode item element");
    check_eq(text_prop(start, "id"), "a", "the node id literal is preserved as a string");
    check(number_prop(start, "x").value_or(-1.0) == 10.0, "the node x literal");
    check(number_prop(start, "y").value_or(-1.0) == 20.0, "the node y literal");
    check(number_prop(start, "width").value_or(-1.0) == 100.0, "the node width literal");
    check(number_prop(start, "height").value_or(-1.0) == 40.0, "the node height literal");
    check_eq(text_prop(start, "label"), "Start", "the node label literal");

    check_eq(root.children[1].element, "Node", "the second node item");
    check_eq(text_prop(root.children[1], "id"), "b", "the second node id");

    const ir::Node& edge = root.children[2];
    check_eq(edge.element, "Edge", "the edge item element");
    check_eq(text_prop(edge, "from"), "a", "the edge from literal");
    check_eq(text_prop(edge, "to"), "b", "the edge to literal");
    check_eq(text_prop(edge, "route"), "orthogonal", "the edge route literal");

    const ir::Node& task = root.children[3];
    check_eq(task.element, "Task", "the task item element");
    check_eq(text_prop(task, "label"), "Work", "the task label literal");
    check(task.children.size() == 2, "the task holds two steps");
    check_eq(task.children[0].element, "Step", "the first step item element");
    check_eq(text_prop(task.children[0], "at"), "a", "the step at literal");
    check(number_prop(task.children[0], "hold").value_or(-1.0) == 1.0, "the step hold literal");
    check(number_prop(task.children[0], "travel").value_or(-1.0) == 2.0, "the step travel literal");
    check_eq(text_prop(task.children[0], "via"), "main", "the step via literal");
    check_eq(task.children[1].element, "Step", "the second step item element");
    check_eq(text_prop(task.children[1], "at"), "b", "the second step at literal");
}

void test_diagnostics() {
    const auto figure = [](const std::string& inner) {
        return "<FlowFigure width={100} height={100}>" + inner + "</FlowFigure>";
    };
    expect(figure("<FlowNode id=\"a\" x={0} y={0} width={1} height={1} />"), "",
           "the minimal figure is accepted");
    expect(figure("<FlowNode id=\"a\" x={1 + 2} y={0} width={1} height={1} />"),
           "TESSERA_FLOWFIGURE_PROP_TYPE", "a dynamic prop expression is rejected");
    expect(figure("<FlowNode id=\"a\" x={0} y={0} width={1} />"), "TESSERA_FLOWFIGURE_MISSING_PROP",
           "the node geometry is required");
    expect(figure("<FlowNode x={0} y={0} width={1} height={1} />"),
           "TESSERA_FLOWFIGURE_MISSING_PROP", "a node needs its string id");
    expect(figure("text"), "TESSERA_FLOWFIGURE_BAD_CHILD", "text inside a figure");
    expect(figure("<FlowStep at=\"a\" />"), "TESSERA_FLOWFIGURE_BAD_CHILD",
           "a step is written inside a task");
    expect(figure("<Box />"), "TESSERA_FLOWFIGURE_UNKNOWN_ELEMENT", "an unknown item element");
    expect(figure("<FlowEdge from=\"a\" to=\"b\" route=\"diagonal\" />"),
           "TESSERA_FLOWFIGURE_BAD_VALUE", "a route outside the enum");
    expect(figure("<FlowEdge from=\"a\" to=\"b\" route=\"curved\" />"), "",
           "the curved route is in the enum");
    expect(figure("<FlowEdge from=\"a\" to=\"b\" route=\"smooth\" />"), "",
           "the smooth route is in the enum");
    expect(figure("<FlowEdge from=\"a\" to=\"b\" waypoints=\"10,20 100,25.5 180,90\" />"), "",
           "a signed decimal point list is accepted");
    expect(figure("<FlowEdge from=\"a\" to=\"b\" waypoints=\"10,20 30\" />"),
           "TESSERA_FLOWFIGURE_BAD_VALUE", "a point needs both coordinates");
    expect(figure("<FlowEdge from=\"a\" to=\"b\" waypoints=\"10;20\" />"),
           "TESSERA_FLOWFIGURE_BAD_VALUE", "points are whitespace-separated");
    expect(figure("<FlowEdge from=\"a\" to=\"b\" waypoints=\"1e2,20\" />"),
           "TESSERA_FLOWFIGURE_BAD_VALUE", "coordinates have no exponent spelling");
    expect(figure("<FlowEdge from=\"a\" to=\"b\" route={\"straight\"} />"), "",
           "a braced string literal is still a literal");
    expect(figure("<FlowEdge from=\"a\" to=\"b\" route={1 + 1} />"), "TESSERA_FLOWFIGURE_PROP_TYPE",
           "a non-literal route is rejected");
    expect(figure("<FlowNode id=\"a\" x={0} y={0} width={1} height={1} wobble=\"x\" />"),
           "TESSERA_FLOWFIGURE_UNKNOWN_PROP", "an unknown item prop");
    expect(figure("{0}"), "TESSERA_FLOWFIGURE_DYNAMIC_CHILD",
           "an expression container child is deferred");
    expect(figure("<FlowTask label=\"x\"><FlowNode id=\"a\" x={0} y={0} width={1} height={1} />"
                  "</FlowTask>"),
           "TESSERA_FLOWFIGURE_BAD_CHILD", "a Task only holds Steps");
}

void test_edge_id_and_step_via() {
    Project project;
    project.add(parse_file("ui/EdgeId.tsx", R"(
export function A() {
  return (
    <FlowFigure width={320} height={200}>
      <FlowNode id="a" x={0} y={0} width={100} height={40} />
      <FlowNode id="b" x={0} y={100} width={100} height={40} />
      <FlowEdge id="main" from="a" to="b" />
      <FlowTask label="Work">
        <FlowStep at="a" via="main" />
      </FlowTask>
    </FlowFigure>
  );
}
)"));
    auto lowered = project.lower("edge");
    check(lowered.has_value(), "the figure lowers: " + first_message(lowered));
    if (!lowered) {
        return;
    }
    ir::IrModule module = into_module(std::move(*lowered));
    check_eq(validation_codes(module), "", "the lowered module validates");

    const ir::Node& root = module.components.front().root;
    check(root.children.size() == 4, "two nodes, one edge and one task");
    if (root.children.size() != 4) {
        return;
    }
    const ir::Node& edge = root.children[2];
    check_eq(edge.element, "Edge", "the edge item element");
    check_eq(text_prop(edge, "id"), "main", "the edge id literal is preserved as a string");
    check_eq(text_prop(edge, "from"), "a", "the edge from literal");
    check_eq(text_prop(edge, "to"), "b", "the edge to literal");

    check(root.children[3].children.size() == 1, "the task holds one step");
    if (root.children[3].children.size() != 1) {
        return;
    }
    const ir::Node& step = root.children[3].children[0];
    check_eq(step.element, "Step", "the step item element");
    check_eq(text_prop(step, "via"), "main", "the step via literal names the edge");
}

void test_node_media_props() {
    Project project;
    project.add(parse_file("ui/Media.tsx", R"(
export function A() {
  return (
    <FlowFigure width={320} height={200}>
      <FlowNode id="a" x={0} y={0} width={100} height={40} image="hero.png" vector="icon.svg"
                pattern="tiles.png" patternSize={24} />
      <FlowNode id="b" x={0} y={100} width={100} height={40} />
    </FlowFigure>
  );
}
)"));
    auto lowered = project.lower("media");
    check(lowered.has_value(), "the media figure lowers: " + first_message(lowered));
    if (!lowered) {
        return;
    }
    ir::IrModule module = into_module(std::move(*lowered));
    check_eq(validation_codes(module), "", "the lowered module validates");

    const ir::Node& root = module.components.front().root;
    check(root.children.size() == 2, "two nodes");
    if (root.children.size() != 2) {
        return;
    }
    check_eq(text_prop(root.children[0], "image"), "hero.png",
             "the node image literal is preserved");
    check_eq(text_prop(root.children[0], "vector"), "icon.svg",
             "the node vector literal is preserved");
    check_eq(text_prop(root.children[0], "pattern"), "tiles.png",
             "the node pattern literal is preserved");
    check(number_prop(root.children[0], "patternSize").value_or(-1.0) == 24.0,
          "the node patternSize literal");
    check_eq(text_prop(root.children[1], "image"), "", "no image prop stays empty");
    check_eq(text_prop(root.children[1], "vector"), "", "no vector prop stays empty");
}

void test_node_gradient_props() {
    Project project;
    project.add(parse_file("ui/Gradient.tsx", R"(
export function A() {
  return (
    <FlowFigure width={320} height={200}>
      <FlowNode id="a" x={0} y={0} width={100} height={40} gradient="linear" angle={45}
                stops="0:#ff0000,0.5:#00ff0080,1:#0000ff" />
      <FlowNode id="b" x={0} y={100} width={100} height={40} gradient="radial" cx={0.25} cy={0.75}
                rx={0.5} ry={0.4} stops="0:#ffffff,1:#000000" />
      <FlowNode id="c" x={200} y={0} width={100} height={40} />
    </FlowFigure>
  );
}
)"));
    auto lowered = project.lower("gradient");
    check(lowered.has_value(), "the gradient figure lowers: " + first_message(lowered));
    if (!lowered) {
        return;
    }
    ir::IrModule module = into_module(std::move(*lowered));
    check_eq(validation_codes(module), "", "the lowered module validates");

    const ir::Node& root = module.components.front().root;
    check(root.children.size() == 3, "three nodes");
    if (root.children.size() != 3) {
        return;
    }
    const ir::Node& linear = root.children[0];
    check_eq(text_prop(linear, "gradient"), "linear", "the linear gradient literal");
    check(number_prop(linear, "angle").value_or(-1.0) == 45.0, "the angle literal");
    check_eq(text_prop(linear, "stops"), "0:#ff0000,0.5:#00ff0080,1:#0000ff",
             "the stops literal is preserved verbatim");
    const ir::Node& radial = root.children[1];
    check_eq(text_prop(radial, "gradient"), "radial", "the radial gradient literal");
    check(number_prop(radial, "cx").value_or(-1.0) == 0.25, "the cx literal");
    check(number_prop(radial, "ry").value_or(-1.0) == 0.4, "the ry literal");
    check(text_prop(root.children[2], "gradient").empty(),
          "a node without a gradient carries no gradient prop");
}

void test_gradient_diagnostics() {
    const auto figure = [](const std::string& inner) {
        return "<FlowFigure width={100} height={100}>" + inner + "</FlowFigure>";
    };
    const std::string node = "<FlowNode id=\"a\" x={0} y={0} width={1} height={1} ";
    expect(figure(node + "stops=\"0:#ff0000\" />"), "TESSERA_FLOWFIGURE_BAD_VALUE",
           "stops without a gradient");
    expect(figure(node + "gradient=\"linear\" />"), "TESSERA_FLOWFIGURE_BAD_VALUE",
           "a gradient needs its stops");
    expect(figure(node + "gradient=\"radial\" angle={45} stops=\"0:#ffffff\" />"),
           "TESSERA_FLOWFIGURE_BAD_VALUE", "angle is linear-only");
    expect(figure(node + "gradient=\"linear\" cx={0.5} stops=\"0:#ffffff\" />"),
           "TESSERA_FLOWFIGURE_BAD_VALUE", "centre props are radial-only");
    expect(figure(node + "gradient=\"conic\" stops=\"0:#ffffff\" />"),
           "TESSERA_FLOWFIGURE_BAD_VALUE", "a shape outside the enum");
    expect(figure(node + "gradient=\"linear\" stops=\"1.5:#ff0000\" />"),
           "TESSERA_FLOWFIGURE_BAD_VALUE", "an offset past 1");
    expect(figure(node + "gradient=\"linear\" stops=\"0:red\" />"), "TESSERA_FLOWFIGURE_BAD_VALUE",
           "a named colour is not a stop");
    expect(figure(node + "gradient=\"linear\" stops=\"0:#ff0000,\" />"),
           "TESSERA_FLOWFIGURE_BAD_VALUE", "a trailing comma is malformed");
    expect(figure(node + "gradient=\"linear\" stops={1} />"), "TESSERA_FLOWFIGURE_PROP_TYPE",
           "stops must be a string literal");
}

void test_edge_without_id() {
    Project project;
    project.add(parse_file("ui/NoEdgeId.tsx", R"(
export function A() {
  return (
    <FlowFigure width={320} height={200}>
      <FlowNode id="a" x={0} y={0} width={100} height={40} />
      <FlowNode id="b" x={0} y={100} width={100} height={40} />
      <FlowEdge from="a" to="b" />
    </FlowFigure>
  );
}
)"));
    auto lowered = project.lower("no_edge_id");
    check(lowered.has_value(), "an edge without an id still lowers: " + first_message(lowered));
    if (!lowered) {
        return;
    }
    ir::IrModule module = into_module(std::move(*lowered));
    check_eq(validation_codes(module), "", "the lowered module validates");

    const ir::Node& root = module.components.front().root;
    check(root.children.size() == 3, "two nodes and one edge");
    if (root.children.size() != 3) {
        return;
    }
    const ir::Node& edge = root.children[2];
    check_eq(edge.element, "Edge", "the edge item element");
    check(text_prop(edge, "id").empty(), "an edge without an id carries no id prop");
    check_eq(text_prop(edge, "from"), "a", "the edge from literal");
    check_eq(text_prop(edge, "to"), "b", "the edge to literal");
}

void test_shadowed_element() {
    // A component declared in the file shadows the library element exactly as it shadows Stage.
    Project project;
    project.add(parse_file("ui/Shadow.tsx", R"(
export function FlowFigure() {
  return <View />;
}
export function Scene() {
  return <FlowFigure />;
}
)"));
    auto lowered = project.lower("shadow");
    check(lowered.has_value(), "the shadowing file lowers: " + first_message(lowered));
    if (!lowered) {
        return;
    }
    const ir::Component* scene = find_component(*lowered, "Scene");
    check(scene != nullptr, "the Scene component");
    if (scene == nullptr) {
        return;
    }
    check(scene->root.kind == ir::NodeKind::Component,
          "a locally declared FlowFigure lowers as a Component, not the figure root");
}

} // namespace

int main() {
    test_happy_path();
    test_diagnostics();
    test_edge_id_and_step_via();
    test_edge_without_id();
    test_node_media_props();
    test_node_gradient_props();
    test_gradient_diagnostics();
    test_shadowed_element();
    return finish("flow figure lowering tests");
}
