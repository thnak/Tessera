// SPDX-License-Identifier: MIT

// The list and string expressions of ADR-066 item 3: `filter`, `slice`, `.length` as `length(...)`,
// the total string methods, and the record spread `{ ...state, field: value }`. The lowering half
// is here; `codegen_list_ops_tests` covers the generated C++ and the evaluator half is in
// `ir_eval_list_ops_tests`.

#include "lowering_hooks_test_util.hpp"

#include <string>
#include <string_view>

namespace {

using namespace lowering_hooks_test;

// A component with one `useState` list and one handler whose body is `body`.
std::string component_with_list_handler(std::string_view body) {
    std::string source = "function A({ rows }: { rows: string[] }) {\n"
                         "  const [items, setItems] = useState<string[]>([]);\n"
                         "  const act = () => {\n";
    source += body;
    source += "  };\n"
              "  return <View onClick={act} />;\n"
              "}";
    return source;
}

void test_filter_lowers_to_list_filter() {
    const auto fixture = parse(component_with_list_handler("    setItems(rows.filter(r => r));\n"));
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "the handler lowers: " + describe_errors(*fixture, lowered));
    if (!lowered) {
        return;
    }
    const std::string text = describe(*lowered);
    check(text.find("listFilter") != std::string::npos ||
              text.find("\"kind\":\"listFilter\"") != std::string::npos,
          "the value is a list filter: " + text);
}

void test_slice_lowers_to_list_slice() {
    const auto fixture = parse(component_with_list_handler("    setItems(rows.slice(0, 2));\n"));
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "the handler lowers: " + describe_errors(*fixture, lowered));
    if (!lowered) {
        return;
    }
    const std::string text = describe(*lowered);
    check(text.find("listSlice") != std::string::npos ||
              text.find("\"kind\":\"listSlice\"") != std::string::npos,
          "the value is a list slice: " + text);
}

// ADR-066 item 3: `.slice` on a declared string state is the `slice` call, so the PinInput
// seeding idiom (`code.slice(0, 1)`) generates `string_slice` instead of the list form. The
// declared type comes from the `useState<string>` argument, read through the resolver seam.
void test_string_slice_lowers_to_string_call() {
    const auto fixture = parse("function A() {\n"
                               "  const [code, setCode] = useState<string>(\"4821\");\n"
                               "  const [cell, setCell] = useState<string>(code.slice(0, 1));\n"
                               "  return <View label={cell} />;\n"
                               "}");
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "the component lowers: " + describe_errors(*fixture, lowered));
    if (!lowered) {
        return;
    }
    const std::string text = describe(*lowered);
    check(text.find("\"callee\":\"slice\"") != std::string::npos,
          "a string state's `.slice` is the `slice` call: " + text);
    check(text.find("listSlice") == std::string::npos,
          "no list slice for a string receiver: " + text);
}

// The negative control: a declared list state keeps the list form byte for byte.
void test_list_state_slice_keeps_list_slice() {
    const auto fixture = parse("function A() {\n"
                               "  const [rows, setRows] = useState<string[]>([]);\n"
                               "  const act = () => { setRows(rows.slice(0, 2)); };\n"
                               "  return <View onClick={act} />;\n"
                               "}");
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "the component lowers: " + describe_errors(*fixture, lowered));
    if (!lowered) {
        return;
    }
    const std::string text = describe(*lowered);
    check(text.find("listSlice") != std::string::npos ||
              text.find("\"kind\":\"listSlice\"") != std::string::npos,
          "a list state's `.slice` stays a list slice: " + text);
}

void test_length_is_the_pure_function() {
    // `.length` is `length(list)`, not a member read, so it lowers to a call.
    const auto fixture =
        parse(component_with_list_handler("    setItems(rows.slice(0, length(rows)));\n"));
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "the handler lowers: " + describe_errors(*fixture, lowered));
    if (!lowered) {
        return;
    }
    check(describe(*lowered).find("\"callee\":\"length\"") != std::string::npos,
          "`length` is a call: " + describe(*lowered));
}

void test_string_methods_lower_to_calls() {
    // A string method takes its receiver as the first argument, so a method call and a function
    // call are one IR shape.
    const auto fixture = parse("function A({ name }: { name: string }) {\n"
                               "  return <View label={name.trim().toUpperCase()} />;\n"
                               "}");
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "the component lowers: " + describe_errors(*fixture, lowered));
}

// ADR-111 item 3: `list.includes(x)` is the `includes` call with the list as its first argument.
void test_list_includes_lowers_to_a_call() {
    const auto fixture = parse("function A({ pick }: { pick: string }) {\n"
                               "  const [sel, setSel] = useState<string[]>([]);\n"
                               "  const act = () => {\n"
                               "    if (sel.includes(pick)) {\n"
                               "      setSel(sel.filter(s => s !== pick));\n"
                               "    }\n"
                               "  };\n"
                               "  return <View onClick={act} />;\n"
                               "}");
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "the handler lowers: " + describe_errors(*fixture, lowered));
    if (lowered) {
        check(describe(*lowered).find("\"callee\":\"includes\"") != std::string::npos,
              "includes is a call: " + describe(*lowered));
    }
}

void test_filter_predicate_must_be_an_expression() {
    // A block body has no IR form: the IR carries the item name and one expression.
    const auto fixture =
        parse(component_with_list_handler("    setItems(rows.filter(r => { return r; }));\n"));
    const auto lowered = lower(*fixture);
    check(!lowered.has_value(), "a block predicate is rejected");
}

void test_filter_needs_one_parameter() {
    const auto fixture =
        parse(component_with_list_handler("    setItems(rows.filter(() => true));\n"));
    const auto lowered = lower(*fixture);
    check(!lowered.has_value(), "a predicate with no parameter is rejected");
}

// Issue #1625: the three sort forms lower to one `listSort` kind, distinguished by its mode.
void test_sort_lowers_to_list_sort() {
    const auto fixture = parse(component_with_list_handler("    setItems(rows.sort());\n"));
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "the handler lowers: " + describe_errors(*fixture, lowered));
    if (!lowered) {
        return;
    }
    const std::string text = describe(*lowered);
    check(text.find("listSort") != std::string::npos, "the value is a list sort: " + text);
    check(text.find("\"mode\":\"default\"") != std::string::npos, "the mode: " + text);
}

void test_sort_by_lowers_to_a_key() {
    const auto fixture = parse(component_with_list_handler("    setItems(rows.sortBy(r => r));\n"));
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "the handler lowers: " + describe_errors(*fixture, lowered));
    if (!lowered) {
        return;
    }
    const std::string text = describe(*lowered);
    check(text.find("\"mode\":\"key\"") != std::string::npos, "the mode: " + text);
    check(text.find("\"item\":\"r\"") != std::string::npos, "the binding: " + text);
}

void test_sort_comparator_lowers_to_less() {
    const auto fixture =
        parse(component_with_list_handler("    setItems(rows.sort((a, b) => a === b));\n"));
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "the handler lowers: " + describe_errors(*fixture, lowered));
    if (!lowered) {
        return;
    }
    const std::string text = describe(*lowered);
    check(text.find("\"mode\":\"less\"") != std::string::npos, "the mode: " + text);
    check(text.find("\"item\":\"a\"") != std::string::npos, "the first binding: " + text);
    check(text.find("\"other\":\"b\"") != std::string::npos, "the second binding: " + text);
}

void test_sort_comparator_must_be_an_expression() {
    const auto fixture =
        parse(component_with_list_handler("    setItems(rows.sort((a, b) => { return a; }));\n"));
    const auto lowered = lower(*fixture);
    check(!lowered.has_value(), "a block comparator is rejected");
}

// Issue #1625: compare is a pure function like min/max.
void test_compare_lowers_to_a_call() {
    const auto fixture =
        parse(component_with_list_handler("    setItems(rows.slice(compare(0, 1)));\n"));
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "the handler lowers: " + describe_errors(*fixture, lowered));
    if (lowered) {
        check(describe(*lowered).find("\"callee\":\"compare\"") != std::string::npos,
              "compare is a call: " + describe(*lowered));
    }
}

// Issue #1625: thenBy nests two stable sorts, the receiver's key outside the new one.
void test_then_by_nests_stable_sorts() {
    const auto fixture =
        parse(component_with_list_handler("    setItems(rows.sortBy(a => a).thenBy(b => b));\n"));
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "the handler lowers: " + describe_errors(*fixture, lowered));
    if (!lowered) {
        return;
    }
    const std::string text = describe(*lowered);
    check(text.find("\"item\":\"a\"") != std::string::npos, "the primary binding: " + text);
    check(text.find("\"item\":\"b\"") != std::string::npos, "the secondary binding: " + text);
}

// Issue #1533: the value forms. A pure-expression `.map` body lowers to `listMap` (next to the
// render form, which stays a dynamic list loop), and `.reduce` to `listReduce`.
void test_map_lowers_to_list_map() {
    const auto fixture = parse(component_with_list_handler("    setItems(rows.map(r => r));\n"));
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "the handler lowers: " + describe_errors(*fixture, lowered));
    if (!lowered) {
        return;
    }
    const std::string text = describe(*lowered);
    check(text.find("listMap") != std::string::npos ||
              text.find("\"kind\":\"listMap\"") != std::string::npos,
          "the value is a list map: " + text);
    check(text.find("\"loop\"") == std::string::npos, "a value map is not a render loop: " + text);
}

void test_map_with_index_lowers_to_list_map() {
    const auto fixture = parse("function A({ rows }: { rows: int[] }) {\n"
                               "  const [items, setItems] = useState<int[]>([]);\n"
                               "  const act = () => { setItems(rows.map((r, i) => i)); };\n"
                               "  return <View onClick={act} />;\n"
                               "}");
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "the handler lowers: " + describe_errors(*fixture, lowered));
    if (!lowered) {
        return;
    }
    const std::string text = describe(*lowered);
    check(text.find("\"kind\":\"listMap\"") != std::string::npos &&
              text.find("\"index\":\"i\"") != std::string::npos,
          "the index binding rides the map: " + text);
}

void test_reduce_lowers_to_list_reduce() {
    const auto fixture =
        parse("function A({ rows }: { rows: int[] }) {\n"
              "  const [total, setTotal] = useState<int>(0);\n"
              "  const act = () => { setTotal(rows.reduce((sum, x) => sum + x, 0)); };\n"
              "  return <View onClick={act} />;\n"
              "}");
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "the handler lowers: " + describe_errors(*fixture, lowered));
    if (!lowered) {
        return;
    }
    const std::string text = describe(*lowered);
    check(text.find("\"kind\":\"listReduce\"") != std::string::npos,
          "the value is a list reduce: " + text);
    check(text.find("\"acc\":\"sum\"") != std::string::npos &&
              text.find("\"item\":\"x\"") != std::string::npos,
          "the accumulator and item bindings ride the reduce: " + text);
}

void test_reduce_without_initial_is_rejected() {
    // The one-argument form (JS's no-init overload) is rejected at lowering: the subset requires
    // the initial value, so an empty list reduces to it rather than throwing.
    const auto fixture = parse_raw("function A({ rows }: { rows: string[] }) {\n"
                                   "  const [items, setItems] = useState<string[]>([]);\n"
                                   "  const act = () => { setItems(rows.reduce(r => r)); };\n"
                                   "  return <View onClick={act} />;\n"
                                   "}");
    const auto lowered = lower(*fixture);
    check(!lowered.has_value(), "a one-argument reduce is rejected");
}

void test_reduce_with_index_is_rejected() {
    // The subset is two bindings (acc, item); a third (index) parameter is rejected by name in
    // lowering, because the IR carries two binding fields.
    const auto fixture =
        parse_raw("function A({ rows }: { rows: int[] }) {\n"
                  "  const [total, setTotal] = useState<int>(0);\n"
                  "  const act = () => { setTotal(rows.reduce((sum, x, i) => sum + x, 0)); };\n"
                  "  return <View onClick={act} />;\n"
                  "}");
    const auto lowered = lower(*fixture);
    check(!lowered.has_value(), "a three-parameter reduce is rejected");
}

void test_map_with_setter_body_is_rejected() {
    // Purity is inherited from expression lowering: a setter call is not a pure value expression,
    // so the map body fails by name on `lower_expr`, exactly as a filter predicate's would.
    const auto fixture =
        parse_raw("function A({ rows }: { rows: string[] }) {\n"
                  "  const [items, setItems] = useState<string[]>([]);\n"
                  "  const act = () => { setItems(rows.map(r => setItems([r]))); };\n"
                  "  return <View onClick={act} />;\n"
                  "}");
    const auto lowered = lower(*fixture);
    check(!lowered.has_value(), "an impure (setter) map body is rejected");
}

void test_unknown_method_is_rejected() {
    // `reverse` mutates its receiver, so it has no pure IR form.
    const auto parsed =
        jsx::parse_module(component_with_list_handler("    setItems(rows.reverse());\n"));
    check(!parsed.ok(), "an unsupported method is rejected");
    check_eq(codes(parsed), "TESSERA_JSX_SUBSET_ARRAY_METHOD;", "the code");
}

} // namespace

int main() {
    test_filter_lowers_to_list_filter();
    test_slice_lowers_to_list_slice();
    test_string_slice_lowers_to_string_call();
    test_list_state_slice_keeps_list_slice();
    test_length_is_the_pure_function();
    test_string_methods_lower_to_calls();
    test_list_includes_lowers_to_a_call();
    test_filter_predicate_must_be_an_expression();
    test_filter_needs_one_parameter();
    test_sort_lowers_to_list_sort();
    test_sort_by_lowers_to_a_key();
    test_sort_comparator_lowers_to_less();
    test_sort_comparator_must_be_an_expression();
    test_compare_lowers_to_a_call();
    test_then_by_nests_stable_sorts();
    test_map_lowers_to_list_map();
    test_map_with_index_lowers_to_list_map();
    test_reduce_lowers_to_list_reduce();
    test_reduce_without_initial_is_rejected();
    test_reduce_with_index_is_rejected();
    test_map_with_setter_body_is_rejected();
    test_unknown_method_is_rejected();
    return finish("lowering list ops tests");
}
