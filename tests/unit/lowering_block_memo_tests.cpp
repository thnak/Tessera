// SPDX-License-Identifier: MIT

// ADR-111 item 2 through the lowering, extended by issue #1533 slice D: a block-body `useMemo`
// folds into one expression before lowering — `const` locals, guards, and `if`/`else` whose
// branches each return — so a memoized `filter` held in a local still reaches a list loop as the
// `listFilter` source. A block outside the pure shapes keeps its named refusal, and an effectful
// call the fold carries through is still refused where every other value expression is: lowering.

#include "lowering_nodes_test_util.hpp"

#include <string>

namespace {

using namespace lowering_nodes_test;

// The folded expression behind `{v}` in a `<Text>` when the memo lowers, or the first lowering
// code when it does not. `state` is the `useState` prelude the memo body reads.
std::string lowered_text(const std::string& prelude, const std::string& memo_body) {
    const auto fixture =
        parse(component(prelude + "  const v = useMemo(() => {\n" + memo_body + "  }, [n]);\n",
                        "<View><Text>{v}</Text></View>"));
    const auto result = lower(*fixture);
    if (!result) {
        return "ERROR " + first_code(result);
    }
    if (result->component.root.children.size() != 1) {
        return "ERROR <no Text child>";
    }
    return expr_text(result->component.root.children[0].text.get());
}

std::string lowered_code(const std::string& prelude, const std::string& memo_body) {
    const std::string text = lowered_text(prelude, memo_body);
    return text.rfind("ERROR ", 0) == 0 ? text.substr(6) : std::string("<lowered: ") + text + ">";
}

// Whether the (unfolded) memo keeps `TESSERA_REACT_UNSUPPORTED_API` from the rules pass.
bool keeps_unsupported_api(const std::string& source) {
    const auto fixture = parse_raw(source);
    for (const auto& diagnostic : fixture->analyzed.diagnostics) {
        if (diagnostic.code == "TESSERA_REACT_UNSUPPORTED_API") {
            return true;
        }
    }
    return false;
}

void test_block_memo_feeds_a_loop() {
    const auto fixture = parse(component(
        "  const [needle, setNeedle] = useState(\"\");\n"
        "  const visible = useMemo(() => {\n"
        "    const open = props.rows.filter((row) => row.open);\n"
        "    return open;\n"
        "  }, [needle]);\n",
        "<View>{visible.map((row) => <Text key={row.id}>{row.label}</Text>)}</View>", "props: P"));
    const auto result = lower(*fixture);
    check(result.has_value(), "a block memo local lowers: " + describe_errors(*fixture, result));
    if (!result || result->component.root.children.size() != 1) {
        check(false, "the loop node is the only child");
        return;
    }
    const ir::Node& node = result->component.root.children[0];
    check(node.loop.has_value() && node.loop->source != nullptr &&
              node.loop->source->kind == ir::ExprKind::ListFilter,
          "the folded memo is the `listFilter` loop source");
    check_eq(node.loop ? expr_text(node.loop->source.get()) : std::string("<none>"),
             "{\"kind\":\"listFilter\",\"item\":\"row\",\"list\":{\"kind\":\"ref\",\"id\":\"prop::"
             "rows\"},"
             "\"predicate\":{\"kind\":\"ref\",\"id\":\"row.open\"}}",
             "the folded source reads the prop list");
}

void test_block_memo_chain_in_text() {
    const auto fixture = parse(component("  const [name, setName] = useState(\"a\");\n"
                                         "  const label = useMemo(() => {\n"
                                         "    const first = name.trim();\n"
                                         "    const shown = first + \"!\";\n"
                                         "    return shown;\n"
                                         "  }, [name]);\n",
                                         "<View><Text>{label}</Text></View>"));
    const auto result = lower(*fixture);
    check(result.has_value(), "a chained block memo lowers: " + describe_errors(*fixture, result));
    if (!result || result->component.root.children.size() != 1) {
        check(false, "one Text child");
        return;
    }
    const std::string text = expr_text(result->component.root.children[0].text.get());
    check(text.find("state::name") != std::string::npos, "the memo reads the state it names");
    check(text.find("\"trim\"") != std::string::npos, "the first local's call is inlined");
}

void test_guard_clause_memo_folds_to_a_conditional() {
    const auto fixture = parse(component("  const [name, setName] = useState(\"a\");\n"
                                         "  const label = useMemo(() => {\n"
                                         "    const first = name.trim();\n"
                                         "    if (first === \"\") { return \"none\"; }\n"
                                         "    return first + \"!\";\n"
                                         "  }, [name]);\n",
                                         "<View><Text>{label}</Text></View>"));
    const auto result = lower(*fixture);
    check(result.has_value(), "a guard-clause memo lowers: " + describe_errors(*fixture, result));
    if (!result || result->component.root.children.size() != 1) {
        check(false, "one Text child");
        return;
    }
    const std::string text = expr_text(result->component.root.children[0].text.get());
    check(text.find("\"conditional\"") != std::string::npos, "the guard is a conditional: " + text);
    check(text.find("none") != std::string::npos, "with the early value");
}

void test_bare_guard_spelling_folds() {
    // `if (c) return a;` (no block) is the same one-statement branch as the braced guard.
    const std::string text =
        lowered_text("  const [n, setN] = useState(1);\n", "    if (n > 10) return 99;\n"
                                                           "    return n;\n");
    check(text.find("\"conditional\"") != std::string::npos, "a bare guard folds: " + text);
    check(text.find("99") != std::string::npos, "the guard value survives: " + text);
}

void test_multiple_guards_fold_in_order() {
    const std::string text =
        lowered_text("  const [n, setN] = useState(1);\n", "    if (n < 0) { return -1; }\n"
                                                           "    if (n > 10) return 99;\n"
                                                           "    return n;\n");
    check(text.find("\"conditional\"") != std::string::npos, "guard chains fold: " + text);
    // `-1` lowers to unary minus over `1`, so the guard values are `1` (negated) and `99`.
    check(text.find("\"value\":1}") != std::string::npos && text.find("99") != std::string::npos,
          "both guard values survive in order: " + text);
    // The first guard's test is the outermost conditional's test.
    check(text.find("\"conditional\"") < text.find("\"op\":\"<\""),
          "the first guard test is the outermost test: " + text);
}

void test_if_else_both_returning_folds() {
    const std::string text =
        lowered_text("  const [n, setN] = useState(1);\n",
                     "    if (n > 5) { return n * 2; } else { return n + 1; }\n");
    check(text.find("\"conditional\"") != std::string::npos, "if/else folds: " + text);
    check(text.find("state::n") != std::string::npos, "both branches read the state: " + text);
}

void test_else_if_chain_folds() {
    const std::string text = lowered_text(
        "  const [n, setN] = useState(1);\n",
        "    if (n < 0) { return -1; } else if (n > 10) { return 99; } else { return n; }\n");
    check(text.find("\"conditional\"") != std::string::npos, "an else-if chain folds: " + text);
    check(text.find("\"value\":1}") != std::string::npos && text.find("99") != std::string::npos,
          "every branch value survives: " + text);
}

void test_branch_locals_are_scoped_to_their_branch() {
    // A local declared before the `if` is visible in both branches; one declared inside the
    // then-branch folds only there (its initializer appears once, under the then value).
    const std::string text =
        lowered_text("  const [n, setN] = useState(1);\n",
                     "    const base = n + 100;\n"
                     "    if (base > 105) { const lifted = base * 2; return lifted; }\n"
                     "    return base;\n");
    check(text.find("\"conditional\"") != std::string::npos, "branch locals fold: " + text);
    check(text.find("100") != std::string::npos, "the shared local is inlined: " + text);
}

void test_local_declared_after_a_guard_folds() {
    const std::string text =
        lowered_text("  const [n, setN] = useState(1);\n", "    if (n > 10) { return 99; }\n"
                                                           "    const doubled = n * 2;\n"
                                                           "    return doubled + 1;\n");
    check(text.find("\"conditional\"") != std::string::npos, "a post-guard local folds: " + text);
    check(text.find("99") != std::string::npos, "the guard value survives: " + text);
}

void test_bare_if_else_spellings_fold() {
    // Only the braced spellings reach the fold: a bare `return` branch leaves the following
    // `else` to be tried as a statement, where the parser refuses it by name
    // (`TESSERA_JSX_SUBSET_STATEMENT`). That is a parser rule for every block body, not a memo
    // rule, so this test pins the braced forms and the evaluator suite pins the bare guard.
    const std::string text =
        lowered_text("  const [n, setN] = useState(1);\n",
                     "    if (n > 5) { return n * 2; } else { return n + 1; }\n");
    check(text.find("\"conditional\"") != std::string::npos, "braced if/else folds: " + text);
    const auto fixture = parse_raw(component(
        "  const [n, setN] = useState(1);\n"
        "  const v = useMemo(() => { if (n > 5) return n * 2; else return n + 1; }, [n]);\n",
        "<View><Text>{v}</Text></View>"));
    bool statement_error = false;
    for (const auto& diagnostic : fixture->parsed.diagnostics) {
        statement_error = statement_error || diagnostic.code == "TESSERA_JSX_SUBSET_STATEMENT";
    }
    check(statement_error, "a bare `else` after a bare return keeps TESSERA_JSX_SUBSET_STATEMENT");
}

void test_final_value_from_list_methods_folds() {
    // A pure list derivation as the final return rides the existing list expressions.
    const auto fixture =
        parse(component("  const [needle, setNeedle] = useState(\"\");\n"
                        "  const ids = useMemo(() => {\n"
                        "    const doubled = props.rows.map((row) => row.id * 2);\n"
                        "    return doubled.filter((id) => id > 0);\n"
                        "  }, [needle]);\n",
                        "<View>{ids.map((id) => <Text key={id}>{id}</Text>)}</View>", "props: P"));
    const auto result = lower(*fixture);
    check(result.has_value(), "a map/filter memo lowers: " + describe_errors(*fixture, result));
    if (!result || result->component.root.children.size() != 1) {
        check(false, "the loop node is the only child");
        return;
    }
    const ir::Node& node = result->component.root.children[0];
    check(node.loop.has_value() && node.loop->source != nullptr &&
              node.loop->source->kind == ir::ExprKind::ListFilter,
          "the folded map/filter memo is the `listFilter` loop source");
}

void test_setter_call_in_a_memo_branch_is_refused_by_lowering() {
    // The fold carries the call through (it cannot see component state), and lowering names it
    // where every other value-expression call is checked: `setN` is not a pure function.
    check_eq(lowered_code("  const [n, setN] = useState(1);\n",
                          "    if (n > 5) { return setN(n); } else { return n; }\n"),
             "TESSERA_IR_UNSUPPORTED", "a setter call in a memo branch is refused by lowering");
}

void test_block_memo_with_control_flow_folds() {
    // The pre-slice-D pin called this unsafe; a guard whose branch declares its own local and
    // returns is now a guarded conditional over the rest.
    const std::string text =
        lowered_text("  const [n, setN] = useState(1);\n", "    if (n) { const b = 1; return b; }\n"
                                                           "    return 2;\n");
    check(text.find("\"conditional\"") != std::string::npos,
          "a branch-local guard folds instead of keeping the refusal: " + text);
}

void test_unsafe_block_memo_is_still_rejected() {
    // A loop-carried accumulation is not an expression fold: the memo keeps the named refusal
    // (a `forEach`-backed lowering is a later slice).
    {
        // `let` never reaches the fold: the parser rejects it where a value is expected, with its
        // own named code (`TESSERA_JSX_SUBSET_MUTATION`), before the memo rule is consulted.
        const auto fixture = parse_raw(
            component("  const [n, setN] = useState(1);\n"
                      "  const v = useMemo(() => { let total = 0; return total; }, [n]);\n",
                      "<View><Text>{v}</Text></View>"));
        bool mutation = false;
        for (const auto& diagnostic : fixture->parsed.diagnostics) {
            mutation = mutation || diagnostic.code == "TESSERA_JSX_SUBSET_MUTATION";
        }
        check(mutation, "a `let` memo is refused at parse time as TESSERA_JSX_SUBSET_MUTATION");
    }
    check(keeps_unsupported_api(component(
              "  const [n, setN] = useState(1);\n"
              "  const v = useMemo(() => { for (const x of [n]) { return x; } return 0; }, [n]);\n",
              "<View><Text>{v}</Text></View>")),
          "a loop memo keeps TESSERA_REACT_UNSUPPORTED_API");
    check(keeps_unsupported_api(
              component("  const [n, setN] = useState(1);\n"
                        "  const v = useMemo(() => { if (n > 5) { return n; } }, [n]);\n",
                        "<View><Text>{v}</Text></View>")),
          "a guard with no tail return keeps TESSERA_REACT_UNSUPPORTED_API");
    check(keeps_unsupported_api(component(
              "  const [n, setN] = useState(1);\n"
              "  const v = useMemo(() => { if (n > 5) { const b = n; } return b; }, [n]);\n",
              "<View><Text>{v}</Text></View>")),
          "a branch local read after the branch keeps TESSERA_REACT_UNSUPPORTED_API");
    check(keeps_unsupported_api(component(
              "  const [n, setN] = useState(1);\n"
              "  const v = useMemo(() => { const a = n; const a = 2; return a; }, [n]);\n",
              "<View><Text>{v}</Text></View>")),
          "a repeated local keeps TESSERA_REACT_UNSUPPORTED_API");
    check(keeps_unsupported_api(component("  const [n, setN] = useState(1);\n"
                                          "  const v = useMemo(() => { const row = n; return "
                                          "[1].map((row) => row + 1)[0]; }, [n]);\n",
                                          "<View><Text>{v}</Text></View>")),
          "a local shadowed by an inner arrow parameter keeps TESSERA_REACT_UNSUPPORTED_API");
    check(keeps_unsupported_api(component("  const [n, setN] = useState(1);\n"
                                          "  const v = useMemo(() => { return; }, [n]);\n",
                                          "<View><Text>{v}</Text></View>")),
          "a bare `return;` keeps TESSERA_REACT_UNSUPPORTED_API");
    check(keeps_unsupported_api(component("  const [n, setN] = useState(1);\n"
                                          "  const v = useMemo(() => { const a = n; }, [n]);\n",
                                          "<View><Text>{v}</Text></View>")),
          "a block with no return keeps TESSERA_REACT_UNSUPPORTED_API");
    check(keeps_unsupported_api(
              component("  const [n, setN] = useState(1);\n"
                        "  const v = useMemo(() => { return <Text>{n}</Text>; }, [n]);\n",
                        "<View><Text>{v}</Text></View>")),
          "a markup result keeps TESSERA_REACT_UNSUPPORTED_API");
}

void test_oversized_fold_is_refused_without_allocating_it() {
    // A doubling chain: each local reads the previous twice, so full inlining is exponential.
    // The per-substitution node cap refuses the link that crosses 2048 instead of allocating it.
    std::string body = "    const v0 = n + n;\n";
    for (int i = 1; i <= 11; ++i) {
        body += "    const v" + std::to_string(i) + " = v" + std::to_string(i - 1) + " + v" +
                std::to_string(i - 1) + ";\n";
    }
    body += "    return v11;\n";
    check(keeps_unsupported_api(component("  const [n, setN] = useState(1);\n"
                                          "  const v = useMemo(() => {\n" +
                                              body + "  }, [n]);\n",
                                          "<View><Text>{v}</Text></View>")),
          "an oversized fold keeps TESSERA_REACT_UNSUPPORTED_API");
}

void test_use_callback_block_body_is_unchanged() {
    // The arrow IS the handler: a setter-call body still desugars to an inline handler and its
    // preview body exposes the set, exactly as before slice D.
    const auto fixture =
        parse(component("  const [n, setN] = useState(1);\n"
                        "  const bump = useCallback(() => { setN(n + 1); }, [n]);\n",
                        "<View><Button onClick={bump}>Bump</Button></View>"));
    const auto result = lower(*fixture);
    check(result.has_value(),
          "a block-body useCallback still lowers: " + describe_errors(*fixture, result));
    if (!result || result->component.root.children.size() != 1) {
        check(false, "one Button child");
        return;
    }
    const ir::Node& node = result->component.root.children[0];
    const auto it = node.events.find("onClick");
    check(it != node.events.end() && it->second.rfind("handler::", 0) == 0,
          "the callback desugars to an inline handler");
}

} // namespace

int main() {
    test_block_memo_feeds_a_loop();
    test_block_memo_chain_in_text();
    test_guard_clause_memo_folds_to_a_conditional();
    test_bare_guard_spelling_folds();
    test_multiple_guards_fold_in_order();
    test_if_else_both_returning_folds();
    test_else_if_chain_folds();
    test_branch_locals_are_scoped_to_their_branch();
    test_local_declared_after_a_guard_folds();
    test_bare_if_else_spellings_fold();
    test_final_value_from_list_methods_folds();
    test_setter_call_in_a_memo_branch_is_refused_by_lowering();
    test_block_memo_with_control_flow_folds();
    test_unsafe_block_memo_is_still_rejected();
    test_oversized_fold_is_refused_without_allocating_it();
    test_use_callback_block_body_is_unchanged();
    return finish("lowering block memo tests");
}
