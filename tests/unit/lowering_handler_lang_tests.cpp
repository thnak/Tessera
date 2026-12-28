// SPDX-License-Identifier: MIT

// ADR-111 items 1, 3 and 4 through the front end and the IR: the `for...of` handler loop, array
// spread (`listConcat`), and `Set<T>` as a unique list. The evaluator half is ir_eval_handler_lang;
// the generated C++ half is codegen_handler_lang_runtime.

#include "lowering_hooks_test_util.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"

#include <string>
#include <string_view>
#include <utility>

namespace {

using namespace lowering_hooks_test;

std::string component_with(std::string_view body) {
    std::string source = "function A() {\n"
                         "  const [items, setItems] = useState<string[]>([\"a\", \"b\"]);\n"
                         "  const [chosen, setChosen] = useState<Set<string>>(new Set());\n"
                         "  const [n, setN] = useState<int>(0);\n"
                         "  const go = () => {\n";
    source += body;
    source += "  };\n  return <View onClick={go} />;\n}";
    return source;
}

bool has_code(const jsx::ModuleParseResult& result, std::string_view code) {
    for (const auto& diagnostic : result.diagnostics) {
        if (diagnostic.code == code) {
            return true;
        }
    }
    return false;
}

void test_for_of_lowers_to_for_each() {
    const auto fixture = parse(component_with("    for (const it of items) {\n"
                                              "      if (it !== \"b\") {\n"
                                              "        setN(n + 1);\n"
                                              "      }\n"
                                              "    }\n"));
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "a for...of lowers: " + describe_errors(*fixture, lowered));
    if (!lowered) {
        return;
    }
    const std::string text = describe(*lowered);
    check(text.find("forEach it of {\"kind\":\"ref\",\"id\":\"state::items\"} do [if ") !=
              std::string::npos,
          "the loop item and source are named: " + text);
    check(text.find("set state::n") != std::string::npos, "the body keeps its setter");
}

void test_loop_item_is_scoped_to_the_body() {
    const auto fixture = parse_raw(component_with("    for (const it of items) { setN(n + 1); }\n"
                                                  "    setN(it.length);\n"));
    check(!fixture->analyzed.diagnostics.empty() || !lower(*fixture).has_value(),
          "the item is not visible after the loop");
}

void test_loop_forms_that_stay_rejected_name_the_supported_form() {
    // Issue #1533: an in-loop `break` is accepted now (its own test below); the classic head, a
    // destructured item and `for...in` stay rejected by name.
    const char* const bodies[] = {"    for (let i = 0; i < 3; i++) { setN(i); }\n",
                                  "    for (const [a, b] of items.slice(0)) { setN(1); }\n",
                                  "    for (const k in items) { setN(1); }\n"};
    for (const char* body : bodies) {
        const std::string source = component_with(body);
        const jsx::ModuleParseResult result = jsx::parse_module(source);
        check(has_code(result, "TESSERA_JSX_SUBSET_STATEMENT") ||
                  has_code(result, "TESSERA_JSX_SUBSET_MUTATION"),
              std::string("a diagnostic for: ") + body);
    }
}

void test_loop_jumps_lower_to_jump_actions() {
    // Issue #1533: `break`/`continue` in a loop body lower to the jump actions, guarded by an
    // `if` exactly as TSX reads.
    const auto fixture = parse(component_with("    for (const it of items) {\n"
                                              "      if (it === \"b\") { break; }\n"
                                              "      if (it === \"a\") { continue; }\n"
                                              "      setN(n + 1);\n"
                                              "    }\n"));
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "the loop jumps lower: " + describe_errors(*fixture, lowered));
    if (!lowered) {
        return;
    }
    const std::string text = describe(*lowered);
    check(text.find("forEach it of") != std::string::npos, "the loop is named: " + text);
    check(text.find("then [break; ]") != std::string::npos, "the guarded break: " + text);
    check(text.find("then [continue; ]") != std::string::npos, "the guarded continue: " + text);
}

void test_loop_sources_include_spreads_and_sets() {
    // Issue #1533: `[...items, x]` and `new Set(items)` are derived list sources, so a handler
    // loop can walk them without a native fallback.
    const auto fixture =
        parse(component_with("    for (const it of [...items, \"z\"]) { setN(n + 1); }\n"
                             "    for (const it of new Set(items)) { setN(n + 10); }\n"));
    const auto lowered = lower(*fixture);
    check(lowered.has_value(),
          "spread and Set loop sources lower: " + describe_errors(*fixture, lowered));
    if (!lowered) {
        return;
    }
    const std::string text = describe(*lowered);
    check(text.find("forEach it of {\"kind\":\"listConcat\"") != std::string::npos,
          "the spread source is the listConcat: " + text);
    check(text.find("forEach it of {\"kind\":\"call\",\"callee\":\"unique\"") != std::string::npos,
          "the Set source is the unique call: " + text);
}

void test_array_spread_lowers_to_list_concat() {
    const auto fixture =
        parse(component_with("    setItems([\"z\", ...items, \"y\", ...items]);\n"));
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "array spread lowers: " + describe_errors(*fixture, lowered));
    if (!lowered) {
        return;
    }
    const std::string text = describe(*lowered);
    check(text.find("\"kind\":\"listConcat\"") != std::string::npos, "a listConcat: " + text);
}

void test_set_state_is_a_unique_list() {
    const auto fixture = parse(component_with("    setChosen(new Set([...chosen, \"a\"]));\n"
                                              "    if (chosen.has(\"a\")) { setN(1); }\n"));
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "Set state lowers: " + describe_errors(*fixture, lowered));
    if (!lowered) {
        return;
    }
    const std::string text = describe(*lowered);
    check(text.find("state state::chosen chosen list<string>") != std::string::npos,
          "Set<string> is list<string>: " + text);
    check(text.find("\"callee\":\"unique\"") != std::string::npos, "new Set(list) is unique()");
    check(text.find("\"callee\":\"includes\"") != std::string::npos, "has() is includes()");
}

void test_set_state_built_at_run_time() {
    // Issue #1618: the initial of a Set state may be built at run time from a list prop or a
    // selection, not only from a literal: new Set(list) is unique(list), and spread, filter, slice,
    // sort and map list expressions lower inside it.
    const std::string source =
        "function A({ options, selection }: { options: string[]; selection: string[] }) {\n"
        "  const [fromOptions, setFromOptions] = useState<Set<string>>(new Set(options));\n"
        "  const [fromSelection, setFromSelection] = "
        "useState<Set<string>>(new Set([...selection, \"a\", \"a\"]));\n"
        "  const [filtered, setFiltered] = "
        "useState<Set<string>>(new Set(options.filter((o) => o !== \"x\")));\n"
        "  const [sliced, setSliced] = "
        "useState<Set<string>>(new Set(options.slice(0, 1)));\n"
        "  const [sorted, setSorted] = "
        "useState<Set<string>>(new Set(options.sort()));\n"
        "  const [mapped, setMapped] = "
        "useState<Set<string>>(new Set(options.map((o) => o.toLowerCase())));\n"
        "  const go = () => { setFromOptions(new Set(options)); };\n"
        "  return <View onClick={go} />;\n"
        "}\n";
    const auto fixture = parse(source);
    const auto lowered = lower(*fixture);
    check(lowered.has_value(),
          "a runtime Set initial lowers: " + describe_errors(*fixture, lowered));
    if (lowered) {
        const std::string text = describe(*lowered);
        for (const char* name :
             {"fromOptions", "fromSelection", "filtered", "sliced", "sorted", "mapped"}) {
            check(text.find(std::string("state state::") + name + " " + name + " list<string>") !=
                      std::string::npos,
                  std::string("Set<string> state ") + name + " is list<string>: " + text);
        }
        check(text.find("{\"kind\":\"ref\",\"id\":\"prop::options\"}") != std::string::npos,
              "new Set(options) names the options prop: " + text);
        check(text.find("{\"kind\":\"ref\",\"id\":\"prop::selection\"}") != std::string::npos,
              "the spread reads the selection prop: " + text);
        check(text.find("\"callee\":\"unique\"") != std::string::npos,
              "new Set(list) is unique(list): " + text);
        check(text.find("\"kind\":\"listConcat\"") != std::string::npos,
              "the spread inside new Set is listConcat: " + text);
        check(text.find("\"kind\":\"listFilter\"") != std::string::npos,
              "the filter inside new Set is listFilter: " + text);
        check(text.find("\"kind\":\"listSlice\"") != std::string::npos,
              "the slice inside new Set is listSlice: " + text);
        check(text.find("\"kind\":\"listSort\"") != std::string::npos,
              "the sort inside new Set is listSort: " + text);
        check(text.find("\"kind\":\"listMap\"") != std::string::npos,
              "the map inside new Set is listMap: " + text);
    }

    const auto bad = parse("function A() {\n"
                           "  const [bad, setBad] = useState<Set<int>>(new Set(1));\n"
                           "  return <View />;\n"
                           "}\n");
    const auto rejected = lower(*bad);
    check(!rejected.has_value(), "a new Set of a non-list expression is rejected");
    check(first_code(rejected) == "TESSERA_IR_UNSUPPORTED",
          "the rejection names the list initial rule (saw `" + first_code(rejected) + "`)");
}

void test_set_mutators_name_the_supported_form() {
    const auto fixture = parse_raw(component_with("    chosen.add(\"a\");\n"));
    const auto lowered = lower(*fixture);
    check(!lowered.has_value() || !fixture->analyzed.diagnostics.empty(),
          "a mutating add is rejected");
}

void test_map_with_another_key_type_stays_rejected() {
    // Record and Map with string keys are the map type (lowering_map_tests); the rest has no form.
    const std::string source =
        "function A() {\n  const [m, setM] = useState<Map<int, int>>(new Map());\n"
        "  return <View />;\n}";
    check(has_code(jsx::parse_module(source), "TESSERA_JSX_TYPE_MAP"),
          "a non-string key keeps TESSERA_JSX_TYPE_MAP");
}

// Issue #1533: a `let` accumulator over a `for...of` loop folds to one `listReduce` local; the
// generated body is the fold expression and no `forEach` action remains.
void test_accumulating_loop_lowers_to_list_reduce() {
    const std::string source = "function A({ rows }: { rows: int[] }) {\n"
                               "  const [n, setN] = useState<int>(0);\n"
                               "  const act = () => {\n"
                               "    let sum = 0;\n"
                               "    for (const row of rows) {\n"
                               "      if (row > 0) { sum += row; }\n"
                               "    }\n"
                               "    setN(sum);\n"
                               "  };\n"
                               "  return <View onClick={act} />;\n"
                               "}\n";
    const auto fixture = parse(source);
    const auto lowered = lower(*fixture);
    check(lowered.has_value(),
          "an accumulating loop lowers: " + describe_errors(*fixture, lowered));
    if (!lowered) {
        return;
    }
    const std::string text = describe(*lowered);
    check(text.find("\"kind\":\"listReduce\"") != std::string::npos,
          "the accumulator is a listReduce: " + text);
    check(text.find("\"acc\":\"sum\"") != std::string::npos &&
              text.find("\"item\":\"row\"") != std::string::npos,
          "the reduce binds the accumulator and item names: " + text);
    check(text.find("forEach") == std::string::npos,
          "the folded accumulator leaves no forEach action: " + text);
    check(text.find("set state::n ") != std::string::npos,
          "the setter after the loop stores the fold: " + text);
}

// Unsupported accumulating shapes keep a named rejection naming the supported fold form.
void test_accumulating_loop_bad_shapes_are_rejected() {
    const auto fixture = parse_raw(component_with("    let acc = 0;\n"
                                                  "    for (const it of items) { setN(1); }\n"
                                                  "    setN(acc);\n"));
    check(has_code(fixture->parsed, "TESSERA_JSX_SUBSET_MUTATION"),
          "a body with a setter call is TESSERA_JSX_SUBSET_MUTATION");
    bool mentions_form = false;
    for (const auto& diagnostic : fixture->parsed.diagnostics) {
        mentions_form =
            mentions_form || diagnostic.suggestion.find("total += x") != std::string::npos;
    }
    check(mentions_form, "the rejection names the accumulating form");
}

// A handler parameter that is a string, or carries one, slices as a string; the list form would
// emit `slice_list` over a `std::string`.
void test_slice_of_a_handler_parameter_is_the_string_form() {
    // The element each handler sits on: a callback prop hands over a string, a field its event.
    const std::pair<const char*, const char*> handlers[] = {
        {"Box", "(v: string) => setText(v.slice(1))"},
        {"Box", "(v: string) => { const s = v; setText(s.slice(1)); }"},
        {"Box", "(v: string) => setText(v.trim().slice(1))"},
        {"TextInput", "(e: TextChangeEvent) => setText(e.value.slice(1))"},
        {"TextInput", "(e) => setText(e.target.value.slice(1))"},
    };
    for (const auto& [element, handler] : handlers) {
        const std::string source =
            std::string("function A() {\n"
                        "  const [text, setText] = useState<string>(\"\");\n"
                        "  return <View><Text>{text}</Text><") +
            element + " onChange={" + handler +
            "} /></View>;\n}\n"
            "function Box({ onChange }: { onChange?: (value: string) => void }) {\n"
            "  return <TextInput onChange={(e: TextChangeEvent) => onChange(e.value)} />;\n}\n";
        const jsx::ModuleParseResult parsed = jsx::parse_module(source);
        const jsx::SourceMap map(source);
        check(parsed.ok(), handler);
        if (!parsed.ok()) {
            continue;
        }
        const rules::AnalyzedModule analyzed =
            rules::analyze_module(*parsed.root, map, {}, nullptr, nullptr, nullptr);
        const std::vector<lowering::ModuleSource> modules{
            lowering::ModuleSource{"ui/A.tsx", parsed.root.get(), &analyzed, &map}};
        const lowering::ModuleLoweringResult lowered = lowering::lower_project(modules, "slice");
        check(lowered.has_value(), handler + std::string(" lowers"));
        if (!lowered) {
            continue;
        }
        const ir::Component* caller = nullptr;
        for (const ir::Component& candidate : lowered->components) {
            caller = candidate.name == "A" ? &candidate : caller;
        }
        check(caller != nullptr, "A lowered");
        if (caller == nullptr) {
            continue;
        }
        const auto& handlers = caller->handlers;
        const ir::Expr* value = handlers.size() == 1 && handlers[0].actions.size() == 1
                                    ? handlers[0].actions[0].value.get()
                                    : nullptr;
        check(value != nullptr && value->kind == ir::ExprKind::Call && value->id == "slice",
              handler + std::string(" is the string slice"));
    }
}

// jsx-subset-v1 section 4: a top-level constant of literals is inlined where it is read.
void test_module_constants_are_inlined() {
    namespace rules = tessera::compiler::rules;
    namespace lowering = tessera::compiler::lowering;
    const std::string source =
        "const START = 3;\n"
        "const STEP = START * 2;\n"
        "function A() {\n"
        "  const [n, setN] = useState(START);\n"
        "  return <View onClick={() => setN(n + STEP)}><Text>{n}</Text></View>;\n"
        "}\n";
    const jsx::ModuleParseResult parsed = jsx::parse_module(source);
    const jsx::SourceMap map(source);
    check(parsed.ok(), "constants parse");
    if (!parsed.ok()) {
        return;
    }
    const rules::AnalyzedModule analyzed =
        rules::analyze_module(*parsed.root, map, {}, nullptr, nullptr, nullptr);
    const std::vector<lowering::ModuleSource> modules{
        lowering::ModuleSource{"ui/A.tsx", parsed.root.get(), &analyzed, &map}};
    const lowering::ModuleLoweringResult lowered = lowering::lower_project(modules, "constants");
    check(lowered.has_value(), "constants lower");
    if (!lowered || lowered->components.size() != 1) {
        return;
    }
    const ir::Component& component = lowered->components.front();
    check(component.state.size() == 1 && component.state[0].type == "int",
          "the state takes the constant's type");
    const bool one_action =
        component.handlers.size() == 1 && component.handlers[0].actions.size() == 1;
    const ir::Expr* sum = one_action ? component.handlers[0].actions[0].value.get() : nullptr;
    check(sum != nullptr && sum->operands.size() == 2 && sum->operands[1] &&
              sum->operands[1]->kind == ir::ExprKind::Binary,
          "a constant of a constant is its literals, not a name");
}

} // namespace

int main() {
    test_module_constants_are_inlined();
    test_slice_of_a_handler_parameter_is_the_string_form();
    test_for_of_lowers_to_for_each();
    test_loop_item_is_scoped_to_the_body();
    test_loop_forms_that_stay_rejected_name_the_supported_form();
    test_loop_jumps_lower_to_jump_actions();
    test_loop_sources_include_spreads_and_sets();
    test_array_spread_lowers_to_list_concat();
    test_set_state_is_a_unique_list();
    test_set_state_built_at_run_time();
    test_set_mutators_name_the_supported_form();
    test_map_with_another_key_type_stays_rejected();
    test_accumulating_loop_lowers_to_list_reduce();
    test_accumulating_loop_bad_shapes_are_rejected();
    return finish("lowering handler lang tests");
}
