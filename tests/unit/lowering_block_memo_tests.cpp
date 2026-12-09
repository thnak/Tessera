// SPDX-License-Identifier: MIT

// ADR-111 item 2 through the lowering: a block-body `useMemo` of `const` locals folds into one
// expression before lowering, so a memoized `filter` held in a local still reaches a list loop as
// the `listFilter` source, and a block outside the safe shape is the same rule error it was.

#include "lowering_nodes_test_util.hpp"

namespace {

using namespace lowering_nodes_test;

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

void test_unsafe_block_memo_is_still_rejected() {
    const auto fixture = parse_raw(component(
        "  const [n, setN] = useState(1);\n"
        "  const v = useMemo(() => { if (n) { const b = 1; return b; } return 2; }, [n]);\n",
        "<View><Text>{v}</Text></View>"));
    bool unsupported = false;
    for (const auto& diagnostic : fixture->analyzed.diagnostics) {
        unsupported = unsupported || diagnostic.code == "TESSERA_REACT_UNSUPPORTED_API";
    }
    check(unsupported, "a block memo with control flow keeps TESSERA_REACT_UNSUPPORTED_API");
}

} // namespace

int main() {
    test_block_memo_feeds_a_loop();
    test_block_memo_chain_in_text();
    test_guard_clause_memo_folds_to_a_conditional();
    test_unsafe_block_memo_is_still_rejected();
    return finish("lowering block memo tests");
}
