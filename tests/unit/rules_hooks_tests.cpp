// SPDX-License-Identifier: MIT

// Hook rules (docs/specs/jsx-subset-v1.md section 7): symbol table, top-level placement,
// declaration order, unknown hooks and accepted forms.

#include "rules_test_util.hpp"

namespace {

using namespace rules_test;

const rules::ComponentAnalysis& only_component(const Fixture& fixture) {
    static const rules::ComponentAnalysis kEmpty;
    check(fixture.analyzed.components.size() == 1, "one component analysed");
    return fixture.analyzed.components.empty() ? kEmpty : fixture.analyzed.components[0];
}

void test_accepted_hooks_fill_the_symbol_table() {
    const auto fixture = analyze(component("  const [count, setCount] = useState<int>(0);\n"
                                           "  const r = useRef<View>(null);\n"
                                           "  const v = useAnimatedValue(0);\n"
                                           "  const doubled = count * 2;\n"
                                           "  // Note: bind::sync\n"
                                           "  useEffect(() => { log(count); }, [count]);\n",
                                           "<View/>", "{ label }: P"));
    check_eq(describe_all(*fixture), "", "no diagnostics for the accepted hook forms");
    const auto& analysis = only_component(*fixture);
    check(analysis.ok, "component is ok");
    check_eq(symbol_text(analysis),
             "label:Prop count:State setCount:StateSetter r:Ref v:AnimatedValue doubled:Local ",
             "symbols in declaration order, props first");
    check(analysis.find("setCount") != nullptr && analysis.find("setCount")->statement == 0,
          "the setter belongs to the useState statement");
    check(analysis.find("missing") == nullptr, "an undeclared name is not found");
    check(analysis.effects.size() == 1 && analysis.effects[0].bind_id == "sync",
          "the effect keeps its bind id");
}

void test_props_parameter_is_a_symbol() {
    const auto fixture = analyze(component("", "<View/>", "props: P"));
    check_eq(symbol_text(only_component(*fixture)), "props:PropsParam ",
             "a non-destructured props parameter is one symbol");
}

void test_hook_in_a_condition_is_rejected() {
    const auto ternary =
        analyze(component("  const [x, setX] = flag ? useState<int>(0) : useState<int>(1);\n"));
    check_eq(describe_all(*ternary),
             "TESSERA_REACT_HOOK_ORDER | 2:28 | useState<int>(0) | hook `useState` is called "
             "inside a condition; hooks are only allowed at the top level of the component body\n"
             "TESSERA_REACT_HOOK_ORDER | 2:47 | useState<int>(1) | hook `useState` is called "
             "inside a condition; hooks are only allowed at the top level of the component body\n",
             "both branches of a conditional hook are reported");
    check(!only_component(*ternary).ok, "the component is flagged");

    const auto logical = analyze(component("  const r = flag && useRef<View>(null);\n"));
    check_eq(describe_all(*logical),
             "TESSERA_REACT_HOOK_ORDER | 2:21 | useRef<View>(null) | hook `useRef` is called "
             "inside a condition; hooks are only allowed at the top level of the component body\n",
             "the right operand of && is a condition");

    const auto either = analyze(component("  const r = flag || useRef<View>(null);\n"));
    check(either->analyzed.diagnostics.size() == 1 &&
              either->analyzed.diagnostics[0].code == "TESSERA_REACT_HOOK_ORDER" &&
              either->analyzed.diagnostics[0].message.find("inside a condition") !=
                  std::string::npos,
          "the right operand of || is a condition");
}

void test_hook_in_a_function_is_rejected() {
    const auto fixture = analyze(component("  // Note: bind::go\n"
                                           "  const go = (): void => { useState<int>(0); };\n"));
    check_eq(describe_all(*fixture),
             "TESSERA_REACT_HOOK_ORDER | 3:28 | useState<int>(0) | hook `useState` is called "
             "inside a function (handler, effect or callback); hooks are only allowed at the "
             "top level of the component body\n"
             "TESSERA_REACT_PREVIEW_BODY | 3:3 | const go = (): void => { useState<int>(0); }; | "
             "the body of native handler `go` is not a preview body, so the designer does nothing "
             "for its event\n",
             "a hook in a handler body");

    const auto effect = analyze(component("  useEffect(() => { useRef<View>(null); }, []);\n"));
    check_eq(describe_all(*effect),
             "TESSERA_REACT_HOOK_ORDER | 2:21 | useRef<View>(null) | hook `useRef` is called "
             "inside a function (handler, effect or callback); hooks are only allowed at the "
             "top level of the component body\n",
             "a hook in an effect body");
}

void test_hook_in_jsx_or_arguments_is_rejected() {
    const auto jsx_attr = analyze(component("", "<View a={useAnimatedValue(1)}/>"));
    check_eq(describe_all(*jsx_attr),
             "TESSERA_REACT_HOOK_ORDER | 2:19 | useAnimatedValue(1) | hook `useAnimatedValue` is "
             "called inside an expression; hooks are only allowed at the top level of the "
             "component body\n",
             "a hook in the returned element");
    const auto args =
        analyze(component("  const [x, setX] = useState<int>(useAnimatedValue(1));\n"));
    check_eq(describe_all(*args),
             "TESSERA_REACT_HOOK_ORDER | 2:35 | useAnimatedValue(1) | hook `useAnimatedValue` is "
             "called inside an expression; hooks are only allowed at the top level of the "
             "component body\n",
             "a hook in the argument of a hook");
}

void test_use_before_declaration_is_rejected() {
    const auto fixture = analyze(component("  const a = count + 1;\n"
                                           "  const [count, setCount] = useState<int>(0);\n"));
    check_eq(describe_all(*fixture),
             "TESSERA_REACT_HOOK_ORDER | 2:13 | count | `count` is used before the hook that "
             "declares it\n",
             "a local reads state declared by a later hook");

    const auto twice = analyze(component("  const a = count + count;\n"
                                         "  const [count, setCount] = useState<int>(0);\n"));
    check_eq(describe_all(*twice),
             "TESSERA_REACT_HOOK_ORDER | 2:13 | count | `count` is used before the hook that "
             "declares it\n",
             "one report per name and statement");

    const auto self = analyze(component("  const [count, setCount] = useState<int>(count);\n"));
    check_eq(describe_all(*self), "",
             "a hook reading its own name is not a use before a later hook (not this rule)");

    const auto effect_first = analyze(component("  useEffect(() => { setCount(1); }, []);\n"
                                                "  const [count, setCount] = useState<int>(0);\n"));
    check_eq(describe_all(*effect_first),
             "TESSERA_REACT_HOOK_ORDER | 2:21 | setCount | `setCount` is used before the hook "
             "that declares it\n",
             "an effect calls a setter declared by a later hook (callee reads count)");

    const auto ordered = analyze(component("  const [count, setCount] = useState<int>(0);\n"
                                           "  const a = count + 1;\n"));
    check_eq(describe_all(*ordered), "", "declared first, used second");
}

void test_unknown_hooks_are_rejected() {
    // `useTheme` and `useBreakpoint` are manifest `environment` hooks (issue #692), so the unknown
    // case uses a name the manifest does not declare.
    const auto top = analyze(component("  const t = useNothing();\n"));
    check_eq(describe_all(*top),
             "TESSERA_REACT_UNKNOWN_HOOK | 2:13 | useNothing | unknown hook `useNothing`: only "
             "useState, useReducer, useEffect, useRef, useAnimatedValue, useId and useLayoutEffect "
             "are available\n",
             "an unknown hook at the top level");
    const auto nested = analyze(component("", "<View a={useNothing()}/>"));
    check_eq(describe_all(*nested),
             "TESSERA_REACT_UNKNOWN_HOOK | 2:19 | useNothing | unknown hook `useNothing`: only "
             "useState, useReducer, useEffect, useRef, useAnimatedValue, useId and useLayoutEffect "
             "are available\n",
             "an unknown hook nested in JSX is unknown first, misplaced second");
    // ADR-066 item 1: only the safe forms of `useMemo`/`useCallback` are accepted, and the parser
    // desugars those before the rules see them. A call that is not the safe form reaches the rules
    // as a call and keeps the unsupported-API diagnostic.
    // `useReducer` left this list with ADR-066 item 4: it is a core hook now, and its form is
    // checked by `rules_reducer_tests`. `useContext` left it with ADR-066 item 5: its form is
    // checked by `rules_context_tests` against the module's `createContext` consts.
    const auto memo = analyze(component("  const m = useMemo(1);\n"));
    check_eq(describe_all(*memo),
             "TESSERA_REACT_UNSUPPORTED_API | 2:13 | useMemo | `useMemo` is not supported in "
             "V1\n",
             "React APIs that the subset names are unsupported, not unknown");
    const auto callback = analyze(component("  const m = useCallback(1);\n"));
    check(callback->analyzed.diagnostics.size() == 1 &&
              callback->analyzed.diagnostics[0].code == "TESSERA_REACT_UNSUPPORTED_API",
          "useCallback is unsupported");
}

// ADR-066 item 1: `useId` and `useLayoutEffect` are core hooks now, so they are neither unknown nor
// unsupported, and they fill the symbol table like any other hook.
// `useReducedMotion()` (#1316) is a manifest `environment` hook like `useBreakpoint()`: no
// arguments, one binding, a `bool` value with the `reduced_motion` provider.
void test_use_reduced_motion_is_an_environment_hook() {
    const auto ok = analyze(component("  const reduced = useReducedMotion();\n", "<View/>"));
    check_eq(describe_all(*ok), "", "`useReducedMotion` is accepted");
    const auto& analysis = only_component(*ok);
    check(analysis.ok, "the component with `useReducedMotion` is ok");
    check_eq(symbol_text(analysis), "reduced:Environment ", "the value is an environment symbol");
    check(analysis.environment.size() == 1, "one environment value is recorded");
    if (!analysis.environment.empty()) {
        check_eq(analysis.environment[0].provider, "reduced_motion",
                 "the provider is the motion flag");
        check_eq(analysis.environment[0].type, "bool", "the value is a bool");
        check(!analysis.environment[0].writable, "the hook is read-only");
    }
    const auto argument = analyze(component("  const reduced = useReducedMotion(true);\n"));
    check(!describe_all(*argument).empty(), "an argument is a form error");
    const auto bare = analyze(component("  useReducedMotion();\n"));
    check(!describe_all(*bare).empty(), "a bare call is a form error: the value would be unread");
}

void test_react_core_hooks_are_accepted() {
    const auto id = analyze(component("  const id = useId();\n", "<View id={id}/>"));
    check_eq(describe_all(*id), "", "`useId` is accepted");
    const auto& id_analysis = only_component(*id);
    check(id_analysis.ok, "the component with `useId` is ok");
    check(id_analysis.find("id") != nullptr, "`useId` binds a symbol");
    check(id_analysis.environment.size() == 1, "`useId` is recorded as an environment value");
    if (!id_analysis.environment.empty()) {
        check_eq(id_analysis.environment[0].provider, "id", "the provider is `id`");
        check_eq(id_analysis.environment[0].type, "string", "the value is a string");
    }

    const auto layout = analyze(component("  // Note: bind::sync\n"
                                          "  useLayoutEffect(() => { log(1); }, []);\n"));
    check_eq(describe_all(*layout), "", "`useLayoutEffect` is accepted");
    const auto& layout_analysis = only_component(*layout);
    check(layout_analysis.effects.size() == 1,
          "`useLayoutEffect` is recorded as an effect, with `useEffect` timing");
    if (!layout_analysis.effects.empty()) {
        check_eq(layout_analysis.effects[0].bind_id, "sync", "the effect keeps its bind id");
    }

    // The form rules are `useEffect`'s, so a missing dependency list is still an error.
    const auto no_deps = analyze(component("  useLayoutEffect(() => { log(1); });\n"));
    check(!only_component(*no_deps).ok, "`useLayoutEffect` without a dependency list is rejected");
    // `useId` takes no arguments and binds one name.
    const auto with_arg = analyze(component("  const id = useId(\"x\");\n"));
    check_eq(describe_all(*with_arg),
             "TESSERA_REACT_HOOK_FORM | 2:3 | const id = useId(\"x\"); | `useId` is not written in "
             "its accepted form\n",
             "`useId` takes no arguments");
}

void test_malformed_hook_forms_are_rejected() {
    const auto state = analyze(component("  const x = useState<int>(0);\n"));
    check_eq(describe_all(*state),
             "TESSERA_REACT_HOOK_FORM | 2:3 | const x = useState<int>(0); | `useState` is not "
             "written in its accepted form\n",
             "useState needs the pair pattern");
    check_eq(state->analyzed.diagnostics[0].suggestion,
             "write `const [x, setX] = useState<T>(init);`", "the suggestion shows the form");
    const auto three = analyze(component("  const [a, b, c] = useState<int>(0);\n"));
    check(three->analyzed.diagnostics.size() == 1 &&
              three->analyzed.diagnostics[0].code == "TESSERA_REACT_HOOK_FORM",
          "exactly two names");
    const auto bare = analyze(component("  useState<int>(0);\n"));
    check(bare->analyzed.diagnostics.size() == 1 &&
              bare->analyzed.diagnostics[0].code == "TESSERA_REACT_HOOK_FORM",
          "a hook used as a bare statement");
    const auto ref = analyze(component("  const r = useRef<View>(0);\n"));
    check_eq(describe_all(*ref),
             "TESSERA_REACT_HOOK_FORM | 2:3 | const r = useRef<View>(0); | `useRef` is not "
             "written in its accepted form\n",
             "the ref initial value must be null");
    const auto animated = analyze(component("  const [v, w] = useAnimatedValue(0);\n"));
    check(animated->analyzed.diagnostics.size() == 1 &&
              animated->analyzed.diagnostics[0].code == "TESSERA_REACT_HOOK_FORM",
          "an animated value is a single name");
    const auto effect = analyze(component("  useEffect(go, []);\n"));
    check_eq(describe_all(*effect),
             "TESSERA_REACT_HOOK_FORM | 2:3 | useEffect(go, []); | `useEffect` is not written "
             "in its accepted form\n",
             "the effect callback must be an arrow function");
    const auto effect_const = analyze(component("  const e = useEffect(() => { go(); }, []);\n"));
    check(effect_const->analyzed.diagnostics.size() == 1 &&
              effect_const->analyzed.diagnostics[0].code == "TESSERA_REACT_HOOK_FORM",
          "the value of useEffect is not used");
    // Issue #1524: the third argument of `useEffect` is the `onError` route, which only an async
    // effect has, so a sync effect with one is an argument error (HOOK_ARG), not a form error: the
    // call's statement shape is the accepted one, the extra argument is what does not fit.
    const auto extra_arg = analyze(component("  useEffect(() => { go(); }, [], 1);\n"));
    check(extra_arg->analyzed.diagnostics.size() == 1 &&
              extra_arg->analyzed.diagnostics[0].code == "TESSERA_REACT_HOOK_ARG",
          "useEffect's third argument is an async effect's onError");
    const auto no_args = analyze(component("  useEffect();\n"));
    check(no_args->analyzed.diagnostics.size() == 1 &&
              no_args->analyzed.diagnostics[0].code == "TESSERA_REACT_HOOK_FORM",
          "useEffect takes a callback");
    const auto with_param = analyze(component("  useEffect((a) => { go(); }, []);\n"));
    check(with_param->analyzed.diagnostics.size() == 1 &&
              with_param->analyzed.diagnostics[0].code == "TESSERA_REACT_HOOK_FORM",
          "the effect callback takes no parameters");
}

void test_an_error_flags_only_its_component() {
    const auto fixture =
        analyze("function Bad() {\n  const t = useNothing();\n  return <View/>;\n}\n"
                "function Good() {\n  const [n, setN] = useState<int>(0);\n"
                "  return <View/>;\n}\n");
    check(fixture->analyzed.components.size() == 2, "two components analysed");
    check(!fixture->analyzed.components[0].ok, "the broken component is flagged");
    check(fixture->analyzed.components[1].ok, "the other component is unaffected");
    check(fixture->analyzed.has_errors(), "the module reports an error");
    check(fixture->analyzed.find_component(0) == &fixture->analyzed.components[0] &&
              fixture->analyzed.find_component(1) == &fixture->analyzed.components[1] &&
              fixture->analyzed.find_component(2) == nullptr,
          "components are found by item index");
}

void test_parser_invalid_items_are_skipped() {
    // A `use...` function is a custom hook since #645, so it is no longer a parser error. The
    // invalid item this test needs is a component whose body the parser refuses.
    const std::string source =
        "function A() {\n  const t = useTheme();\n  return <View/>;\n  const u = 1;\n}\n"
        "type T = { a: int };\n";
    const auto parsed = jsx::parse_module(source);
    check(!parsed.ok() && parsed.root != nullptr, "the invalid component is a parser error");
    const jsx::SourceMap map(source);
    const auto analyzed = rules::analyze_module(*parsed.root, map);
    check(analyzed.components.size() == 1, "the invalid component is listed");
    if (analyzed.components.empty()) {
        return;
    }
    check(!analyzed.components[0].ok, "it is flagged");
    check(analyzed.diagnostics.empty(), "analysis adds no diagnostics for an invalid item");
    check(analyzed.components[0].symbols.empty(), "nothing was analysed");
}

} // namespace

int main() {
    test_accepted_hooks_fill_the_symbol_table();
    test_props_parameter_is_a_symbol();
    test_hook_in_a_condition_is_rejected();
    test_hook_in_a_function_is_rejected();
    test_hook_in_jsx_or_arguments_is_rejected();
    test_use_before_declaration_is_rejected();
    test_unknown_hooks_are_rejected();
    test_react_core_hooks_are_accepted();
    test_use_reduced_motion_is_an_environment_hook();
    test_malformed_hook_forms_are_rejected();
    test_an_error_flags_only_its_component();
    test_parser_invalid_items_are_skipped();
    return finish("rules hooks tests");
}
