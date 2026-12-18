// SPDX-License-Identifier: MIT
//
// ADR-140 sections 3.1 and 3.2 (#1797): function values and closures, functional state updates,
// render props, callbacks through props, higher-order components, dynamic and recursive components.
// Direct evaluator cases pin the closure and budget semantics; the sample cases lower interpreted
// TSX and build its scene tree, so the acceptance samples run end to end.

#include "scene_build.hpp"
#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/expr.hpp"
#include "tessera/compiler/ir/ir_json.hpp"
#include "tessera/compiler/ir/node.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace eval = tessera::compiler::eval;
namespace ir = tessera::compiler::ir;
namespace jsx = tessera::compiler::jsx;
namespace lowering = tessera::compiler::lowering;
namespace rules = tessera::compiler::rules;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "interpreter_functions: " << message << "\n";
        ++failures;
    }
}

void collect_texts(const tessera::ui::Node& node, std::vector<std::string>& out) {
    if (const auto& paint = node.paint_data();
        paint && paint->kind == tessera::ui::PaintKind::Text && !paint->text.empty()) {
        out.push_back(paint->text);
    }
    for (const auto& child : node.children()) {
        if (child) {
            collect_texts(*child, out);
        }
    }
}

struct SceneOutcome {
    std::string error;
    std::vector<std::string> texts;
    ir::IrModule module;
};

SceneOutcome evaluate_scene(std::string_view source, std::string_view component_name) {
    SceneOutcome out;
    jsx::FrontEndOptions options;
    options.tier = jsx::Tier::Interpreted;
    jsx::ModuleParseResult parsed = jsx::parse_module(source, {}, options);
    if (!parsed.ok() || parsed.root == nullptr) {
        out.error = parsed.diagnostics.empty() ? "parse failed"
                                               : std::string(parsed.diagnostics.front().code) +
                                                     ": " + parsed.diagnostics.front().message;
        return out;
    }
    jsx::SourceMap map(source);
    rules::AnalyzedModule analyzed = rules::analyze_module(*parsed.root, map);
    if (analyzed.has_errors()) {
        out.error = std::string(analyzed.diagnostics.front().code) + ": " +
                    analyzed.diagnostics.front().message;
        return out;
    }
    lowering::ModuleSource module_source{"ui/Test.tsx", parsed.root.get(), &analyzed, &map};
    const std::vector<lowering::ModuleSource> sources{module_source};
    auto lowered = lowering::lower_project(sources, "test");
    if (!lowered) {
        out.error = lowered.error().empty() ? "lower failed"
                                            : std::string(lowered.error().front().code) + ": " +
                                                  lowered.error().front().message;
        return out;
    }
    out.module.name = lowered->name;
    out.module.components = std::move(lowered->components);
    out.module.bindings = std::move(lowered->bindings);
    out.module.stylesheets = std::move(lowered->stylesheets);
    out.module.types = std::move(lowered->types);
    out.module.stores = std::move(lowered->stores);
    out.module.dynamic_features = std::move(lowered->dynamic_features);
    auto identity = tessera::compiler::ids::assign_identity(out.module, "test");
    if (!identity) {
        out.error = identity.error().message;
        return out;
    }
    const auto diagnostics = ir::validate(out.module);
    if (!diagnostics.empty()) {
        out.error = std::string(diagnostics.front().code) + ": " + diagnostics.front().message;
        return out;
    }
    const auto component = std::find_if(
        out.module.components.begin(), out.module.components.end(),
        [&](const ir::Component& candidate) { return candidate.name == component_name; });
    if (component == out.module.components.end()) {
        out.error = "component not found";
        return out;
    }
    tessera::ui::Node root(1);
    eval::Scope scope;
    tessera::compiler::codegen::cli::InstanceScopes instances;
    tessera::compiler::codegen::cli::SceneBuildResult built =
        tessera::compiler::codegen::cli::build_scene(*component, root, scope, &out.module,
                                                     &instances);
    if (!built.error.empty()) {
        out.error = built.error;
        return out;
    }
    collect_texts(root, out.texts);
    return out;
}

bool has_text(const SceneOutcome& outcome, std::string_view text) {
    return std::find(outcome.texts.begin(), outcome.texts.end(), text) != outcome.texts.end();
}

bool has_feature(const ir::IrModule& module, std::string_view feature) {
    return std::find(module.dynamic_features.begin(), module.dynamic_features.end(), feature) !=
           module.dynamic_features.end();
}

void test_stale_closure_scripted_sequence() {
    // React capture semantics: a closure sees the values of the render that created it. Script the
    // sequence render n=0 -> read0, functional setter n=1 -> render read1, functional setter n=2
    // -> render read2, and interleave calls against the older closures.
    eval::Evaluator evaluator;
    auto lambda = ir::make_lambda({}, ir::make_ref("n"));
    ir::Action increment;
    increment.kind = ir::ActionKind::Set;
    increment.target = "state::n";
    increment.value = ir::make_lambda(
        {"x"}, ir::make_binary("+", ir::make_ref("x"), ir::make_literal(std::int64_t{1})));
    std::vector<ir::Action> increment_actions;
    increment_actions.push_back(std::move(increment));

    eval::Scope render_scope;
    render_scope["n"] = eval::Value::of_int(0);
    eval::Scope state;
    state["state::n"] = eval::Value::of_int(0);

    auto read0 = evaluator.evaluate(*lambda, render_scope);
    check(read0 && read0->as_function() != nullptr, "render n=0 creates a closure value");
    if (!read0) {
        return;
    }
    auto run_increment = [&]() -> bool {
        auto ran = evaluator.run(increment_actions, state);
        if (!ran) {
            check(false, "the functional setter runs: " + ran.error().message);
            return false;
        }
        render_scope["n"] = state.at("state::n"); // the next render sees the new cell value
        return true;
    };
    if (!run_increment()) {
        return;
    }
    auto read1 = evaluator.evaluate(*lambda, render_scope);
    if (!read1 || !run_increment()) {
        check(false, "render n=1 creates a closure and the second update runs");
        return;
    }
    auto read2 = evaluator.evaluate(*lambda, render_scope);
    check(read1 && read2, "render n=2 creates a closure value");
    if (!read1 || !read2) {
        return;
    }

    auto read = ir::make_invoke(ir::make_ref("read"), {});
    eval::Scope call_scope;
    auto call_int = [&](const eval::Value& closure) -> std::int32_t {
        call_scope["read"] = closure;
        auto value = evaluator.evaluate(*read, call_scope);
        return value && value->as_int() != nullptr ? *value->as_int() : -999;
    };
    check(call_int(*read0) == 0, "the n=0 closure still returns 0 after two updates (stale)");
    check(call_int(*read1) == 1, "the n=1 closure still returns 1 after the n=2 update");
    check(call_int(*read2) == 2, "the n=2 closure returns the current render value");
    const eval::Value& n = state.at("state::n");
    check(n.as_int() != nullptr && *n.as_int() == 2,
          "setX(x => x + 1) read the current cell on each of the two calls");
}

void test_recursion_budget_and_element_value() {
    eval::Evaluator evaluator;
    std::vector<ir::ExprPtr> call_args;
    call_args.push_back(ir::make_literal(std::int64_t{0}));
    auto loop = ir::make_lambda({"x"}, ir::make_invoke(ir::make_ref("loop"), std::move(call_args)));
    loop->id = "loop";
    auto function = evaluator.evaluate(*loop, eval::Scope{});
    check(function && function->as_function() != nullptr, "a named recursive lambda evaluates");
    if (!function) {
        return;
    }
    evaluator.set_budget(eval::Evaluator::Budget{0, 0, 6});
    std::vector<eval::Value> args{eval::Value::of_int(0)};
    auto called = evaluator.apply_function(*function->as_function(), args, 0);
    check(!called && called.error().code == "TESSERA_IR_EVAL_DEPTH",
          "runaway function recursion reports the evaluator depth budget");

    auto node = std::make_shared<ir::Node>();
    node->kind = ir::NodeKind::Text;
    node->id = "node::1";
    node->text = ir::make_literal(std::string("hello"));
    auto element_expr = ir::make_element(node);
    eval::Scope scope;
    scope["name"] = eval::Value::of_int(7);
    auto element = evaluator.evaluate(*element_expr, scope);
    check(element && element->as_element() != nullptr &&
              element->as_element()->node == node.get() &&
              element->as_element()->captured.size() == 1,
          "an element expression evaluates to an element value with its captured scope");
}

void test_render_prop_and_callback_arguments() {
    const SceneOutcome rendered =
        evaluate_scene("type Props = { render: (label: string) => JSX.Element };\n"
                       "function Renderer({ render }: Props) {\n"
                       "  return <View>{render(\"Hello\")}</View>;\n"
                       "}\n"
                       "function App() {\n"
                       "  return <Renderer render={(label: string) => <Text>{label}</Text>} />;\n"
                       "}\n",
                       "App");
    check(rendered.error.empty(), "the render-prop sample evaluates: " + rendered.error);
    check(has_text(rendered, "Hello"), "the render prop's element is built with its argument");
    check(has_feature(rendered.module, "function-value"),
          "the render-prop unit records the function-value dynamic feature");
}

void test_higher_order_component() {
    const SceneOutcome rendered = evaluate_scene(
        "type CardProps = { title: string };\n"
        "function Card({ title }: CardProps) { return <Text>{title}</Text>; }\n"
        "function withBadge(Wrapped: unknown) {\n"
        "  return (props) => <View><Text>badge</Text><Wrapped {...props} /></View>;\n"
        "}\n"
        "function App() {\n"
        "  const Wrapped = withBadge(Card);\n"
        "  return <Wrapped title=\"Hello\" />;\n"
        "}\n",
        "App");
    check(rendered.error.empty(), "the higher-order component sample evaluates: " + rendered.error);
    check(has_text(rendered, "badge") && has_text(rendered, "Hello"),
          "an HOC wraps a component passed as a value and forwards spread props");
}

void test_dynamic_component_and_recursive_tree() {
    const SceneOutcome dynamic = evaluate_scene("function A() { return <Text>A</Text>; }\n"
                                                "function B() { return <Text>B</Text>; }\n"
                                                "function App() {\n"
                                                "  const pick = false;\n"
                                                "  const C = pick ? A : B;\n"
                                                "  return <C />;\n"
                                                "}\n",
                                                "App");
    check(dynamic.error.empty(), "the dynamic component sample evaluates: " + dynamic.error);
    check(has_text(dynamic, "B"), "a runtime component value instantiates the chosen component");
    check(has_feature(dynamic.module, "dynamic-component"),
          "the dynamic component unit records the dynamic-component feature");

    const SceneOutcome from_prop = evaluate_scene(
        "type Props = { C: unknown; label: string };\n"
        "function Shell({ C, label }: Props) { return <C label={label} />; }\n"
        "function Leaf({ label }: { label: string }) { return <Text>{label}</Text>; }\n"
        "function App() { return <Shell C={Leaf} label=\"from prop\" />; }\n",
        "App");
    check(from_prop.error.empty(),
          "a component computed from a prop evaluates: " + from_prop.error);
    check(has_text(from_prop, "from prop"),
          "a dynamic component passed through a prop builds with its props");

    const SceneOutcome tree = evaluate_scene("type TreeProps = { depth: int };\n"
                                             "function Tree({ depth }: TreeProps) {\n"
                                             "  return <View><Text>level {depth}</Text>"
                                             "    {depth > 0 && <Tree depth={depth - 1} />}\n"
                                             "  </View>;\n"
                                             "}\n"
                                             "function App() { return <Tree depth={3} />; }\n",
                                             "App");
    check(tree.error.empty(), "the recursive tree sample evaluates: " + tree.error);
    check(has_text(tree, "level 3") && has_text(tree, "level 2") && has_text(tree, "level 1") &&
              has_text(tree, "level 0"),
          "recursive components terminate at their base case");
    check(has_feature(tree.module, "recursive-component"),
          "the recursive component unit records the recursive-component feature");

    const SceneOutcome runaway =
        evaluate_scene("function A() { return <View><A /></View>; }\n", "A");
    check(
        !runaway.error.empty() && runaway.error.find("TESSERA_IR_EVAL_DEPTH") != std::string::npos,
        "runaway component recursion reports the depth budget with a diagnostic: " + runaway.error);
}

void test_local_functions_and_callbacks() {
    const SceneOutcome local =
        evaluate_scene("function App() {\n"
                       "  const twice = (n: int) => n * 2;\n"
                       "  function triple(n: int) {\n"
                       "    const step = n * 3;\n"
                       "    return step;\n"
                       "  }\n"
                       "  function Badge() { return <Text>local</Text>; }\n"
                       "  return <View><Text>{triple(twice(2))}</Text><Badge /></View>;\n"
                       "}\n",
                       "App");
    check(local.error.empty(), "local helper functions, arrow values and a local component "
                               "evaluate: " +
                                   local.error);
    check(has_text(local, "12"),
          "a local helper and an arrow value are first-class functions called by expression");
    check(has_text(local, "local"), "a function declared inside a component is a component value");

    const SceneOutcome callback =
        evaluate_scene("type Props = { format: (n: int) => int };\n"
                       "function Row({ format }: Props) { return <Text>{format(2)}</Text>; }\n"
                       "function App() { return <Row format={(n: int) => n + 1} />; }\n",
                       "App");
    check(callback.error.empty(), "a callback passed through props evaluates: " + callback.error);
    check(has_text(callback, "3"), "a callback prop is invoked with its evaluated argument");
}

void test_compiled_tier_function_value_diagnostic() {
    const char* source = "function App() { const f = (x: int) => x + 1; return <View />; }\n";
    jsx::ModuleParseResult parsed = jsx::parse_module(source);
    check(parsed.ok(), "the compiled-tier function value parses");
    if (!parsed.root) {
        return;
    }
    jsx::SourceMap map(source);
    rules::AnalyzedModule analyzed = rules::analyze_module(*parsed.root, map);
    bool reported = false;
    for (const jsx::Diagnostic& diagnostic : analyzed.diagnostics) {
        if (diagnostic.code == "TESSERA_JSX_SUBSET_FUNCTION_VALUE" &&
            diagnostic.message.find("interpreted tier only") != std::string::npos) {
            reported = true;
        }
    }
    check(reported, "the compiled tier keeps TESSERA_JSX_SUBSET_FUNCTION_VALUE as the tier "
                    "diagnostic for function values");

    const char* dynamic_source = "function A() { return <Text>A</Text>; }\n"
                                 "function App() { const C = A; return <C />; }\n";
    jsx::ModuleParseResult dynamic_parsed = jsx::parse_module(dynamic_source);
    check(dynamic_parsed.ok(), "the compiled-tier dynamic component parses");
    if (!dynamic_parsed.root) {
        return;
    }
    jsx::SourceMap dynamic_map(dynamic_source);
    rules::AnalyzedModule dynamic_analyzed =
        rules::analyze_module(*dynamic_parsed.root, dynamic_map);
    lowering::ModuleSource module_source{"ui/Dynamic.tsx", dynamic_parsed.root.get(),
                                         &dynamic_analyzed, &dynamic_map};
    const std::vector<lowering::ModuleSource> sources{module_source};
    auto dynamic_lowered = lowering::lower_project(sources, "test");
    bool dynamic_reported = false;
    if (!dynamic_lowered) {
        for (const auto& error : dynamic_lowered.error()) {
            if (error.code == "TESSERA_JSX_SUBSET_FUNCTION_VALUE") {
                dynamic_reported = true;
            }
        }
    }
    check(dynamic_reported, "the compiled tier reports TESSERA_JSX_SUBSET_FUNCTION_VALUE for a "
                            "dynamic component tag");
}

} // namespace

int main() {
    test_stale_closure_scripted_sequence();
    test_recursion_budget_and_element_value();
    test_render_prop_and_callback_arguments();
    test_higher_order_component();
    test_dynamic_component_and_recursive_tree();
    test_local_functions_and_callbacks();
    test_compiled_tier_function_value_diagnostic();
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "interpreter_functions: ok\n";
    return 0;
}
