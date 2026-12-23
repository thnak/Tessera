// SPDX-License-Identifier: MIT

// Issue #1533: the handler and state spellings that are front-end rewrites of forms the IR already
// has (`switch`, `forEach`, destructured fields, map and set iteration, filtered entries) and the
// ones that stay refused by name. The generated C++ half is codegen_iteration_runtime.

#include "lowering_hooks_test_util.hpp"

#include <string>
#include <string_view>

namespace {

using namespace lowering_hooks_test;

std::string component_with(std::string_view body) {
    std::string source = "function A() {\n"
                         "  const [items, setItems] = useState<string[]>([\"a\"]);\n"
                         "  const [m, setM] = useState<Map<string, int>>(new Map());\n"
                         "  const [picked, setPicked] = useState<Set<string>>(new Set());\n"
                         "  const [n, setN] = useState<int>(0);\n"
                         "  const go = () => {\n";
    source += body;
    source += "  };\n  return <View onClick={go} />;\n}";
    return source;
}

// The lowered module of a handler body, or an empty string after a failed check.
std::string lowered_text(std::string_view body) {
    const auto fixture = parse(component_with(body));
    const auto lowered = lower(*fixture);
    check(lowered.has_value(),
          std::string(body) + " lowers: " + describe_errors(*fixture, lowered));
    return lowered ? describe(*lowered) : std::string();
}

bool contains(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

// The first diagnostic the body gets, from the parser or from lowering.
std::string refusal(std::string_view body) {
    const auto fixture = parse_raw(component_with(body));
    if (!fixture->parsed.diagnostics.empty()) {
        return std::string(fixture->parsed.diagnostics.front().code);
    }
    const auto lowered = lower(*fixture);
    return lowered ? std::string() : std::string(lowered.error().front().code);
}

void test_switch_is_an_if_chain() {
    const std::string text = lowered_text("    switch (n) {\n"
                                          "    case 0: setN(1); break;\n"
                                          "    case 1:\n"
                                          "    case -2: { setN(3); break; }\n"
                                          "    default: setN(0);\n"
                                          "    }\n");
    check(contains(text, "if "), "the switch is an if: " + text);
    check(contains(text, "||"), "the grouped cases share one condition: " + text);
}

void test_switch_refusals() {
    constexpr std::string_view kCode = "TESSERA_JSX_SUBSET_STATEMENT";
    check(refusal("    switch (n) { case 0: setN(1); case 1: setN(2); }\n") == kCode,
          "fall-through");
    check(refusal("    switch (n) { case 0: if (n > 0) break; setN(1); break; }\n") == kCode,
          "a break inside an if");
    check(refusal("    switch (n + 1) { case 0: setN(1); }\n") == kCode, "a computed subject");
    check(refusal("    switch (n) { case n: setN(1); }\n") == kCode, "a label that is no literal");
    check(refusal("    switch (n) { default: setN(1); }\n") == kCode, "only a default");
    check(refusal("    switch (n) { case 0: break; setN(1); }\n") == kCode, "dead code");
}

void test_for_each_is_a_loop() {
    const std::string text =
        lowered_text("    items.forEach((x) => { if (x === \"\") return; setN(n + 1); });\n"
                     "    m.forEach((v) => setN(v));\n"
                     "    picked.forEach((p) => setN(2));\n");
    check(contains(text, "forEach x of {\"kind\":\"ref\",\"id\":\"state::items\"}"),
          "a list walks itself: " + text);
    check(contains(text, "continue"), "a bare return is continue: " + text);
    check(contains(text, "forEach v of {\"kind\":\"call\",\"callee\":\"mapValues\""),
          "a map walks its values: " + text);
}

void test_for_each_refusals() {
    constexpr std::string_view kMethod = "TESSERA_JSX_SUBSET_ARRAY_METHOD";
    check(refusal("    items.forEach((x, i) => setN(i));\n") == kMethod, "an index parameter");
    check(refusal("    const r = items.forEach((x) => setN(1));\n") == kMethod, "a value position");
    check(refusal("    items.forEach((x) => { return x; });\n") == "TESSERA_JSX_SUBSET_STATEMENT",
          "a returned value");
}

void test_map_and_set_iteration() {
    const std::string text =
        lowered_text("    for (const v of m.values()) { setN(v); }\n"
                     "    for (const k of m.keys()) { setN(1); }\n"
                     "    for (const [k, v] of m) { setN(v); }\n"
                     "    for (const [k] of m.entries()) { setN(1); }\n"
                     "    setN(Array.from(picked).length + [...m.values()].length);\n"
                     "    setN(Object.entries(m).filter(([k, v]) => v > 0).length);\n");
    check(contains(text, "forEach v of {\"kind\":\"call\",\"callee\":\"mapValues\""),
          "m.values(): " + text);
    check(contains(text, "forEach k of {\"kind\":\"call\",\"callee\":\"mapKeys\""),
          "keys and entries walk the keys: " + text);
    check(contains(text, "listFilter"), "filtered entries filter the keys: " + text);
}

void test_iteration_refusals() {
    constexpr std::string_view kCode = "TESSERA_IR_UNSUPPORTED";
    check(refusal("    for (const k of items.keys()) { setN(1); }\n") == kCode,
          "a list has no keys()");
    check(refusal("    for (const [a, b] of items) { setN(1); }\n") == kCode,
          "a list has no entries");
    check(refusal("    setN(Array.from(m).length);\n") == kCode, "Array.from over a map");
    check(refusal("    const e = Object.entries(m).filter(([k, v]) => v > 0);\n") ==
              "TESSERA_JSX_SUBSET_LITERAL",
          "a filtered entry list is no value");
}

void test_destructured_fields() {
    const std::string source = "type R = { id: string; qty: int };\n"
                               "function A() {\n"
                               "  const [rows, setRows] = useState<R[]>([]);\n"
                               "  const [n, setN] = useState<int>(0);\n"
                               "  const go = () => {\n"
                               "    for (const { id, qty } of rows) { setN(qty); }\n"
                               "    for (const row of rows) { const { qty: c } = row; setN(c); }\n"
                               "  };\n  return <View onClick={go} />;\n}";
    const auto fixture = parse(source);
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "fields lower: " + describe_errors(*fixture, lowered));
    if (lowered) {
        check(contains(describe(*lowered), "forEach tsr_row0 of"),
              "the unnamed item gets a name: " + describe(*lowered));
    }
    constexpr std::string_view kCode = "TESSERA_JSX_SUBSET_STATEMENT";
    check(refusal("    const { a, ...rest } = items;\n") == kCode, "a rest element");
    check(refusal("    const { a = 1 } = items;\n") == kCode, "a default");
}

// The accumulating loop inside a block `useMemo` folds; its `reduce` parameter shares the name of
// the local it initializes, which shadows nothing.
void test_looping_memo_folds() {
    const std::string source =
        "function A() {\n"
        "  const [items, setItems] = useState<int[]>([1]);\n"
        "  const total = useMemo(() => { let t = 0; for (const x of items) { t += x; } "
        "return t + 1; }, [items]);\n"
        "  const [n, setN] = useState<int>(0);\n"
        "  const go = () => { setN(total); };\n  return <View onClick={go} />;\n}";
    const auto fixture = parse(source);
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "a looping memo lowers: " + describe_errors(*fixture, lowered));
    if (lowered) {
        check(contains(describe(*lowered), "listReduce"), "it is a fold: " + describe(*lowered));
    }
}

} // namespace

int main() {
    test_switch_is_an_if_chain();
    test_switch_refusals();
    test_for_each_is_a_loop();
    test_for_each_refusals();
    test_map_and_set_iteration();
    test_iteration_refusals();
    test_destructured_fields();
    test_looping_memo_folds();
    return finish("lowering iteration tests");
}
