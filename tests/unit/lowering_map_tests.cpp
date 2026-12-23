// SPDX-License-Identifier: MIT

// ADR-111 item 4 through the front end and the IR: `Record<string, T>` / `Map<string, T>` state is
// the `map<string,T>` type, and its reads and copy-writes are the `map*` calls. The generated C++
// half is codegen_map_state_runtime.

#include "lowering_hooks_test_util.hpp"

#include <string>
#include <string_view>

namespace {

using namespace lowering_hooks_test;

std::string component_with(std::string_view body) {
    std::string source = "function A() {\n"
                         "  const [m, setM] = useState<Record<string, int>>({ \"a\": 1 });\n"
                         "  const [names, setNames] = useState<Map<string, string>>(new Map());\n"
                         "  const [k, setK] = useState<string>(\"x\");\n"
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

bool contains(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

void test_state_types_and_initials() {
    const auto fixture = parse(component_with("    setN(1);\n"));
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "map state lowers: " + describe_errors(*fixture, lowered));
    if (!lowered) {
        return;
    }
    const std::string text = describe(*lowered);
    check(contains(text, "m map<string,int>"), "Record<string, int> is map<string,int>: " + text);
    check(contains(text, "names map<string,string>"), "Map<string, string> is a map: " + text);
    check(contains(text, "\"callee\":\"mapOf\""), "the initials are mapOf literals: " + text);
}

void test_copy_write_and_reads() {
    const auto fixture = parse(component_with("    setM({ ...m, [k]: m[k] + 1 });\n"
                                              "    setNames(new Map(names).set(k, \"v\"));\n"
                                              "    if (names.has(k)) { setK(names.get(k)); }\n"
                                              "    setN(Object.keys(m).length);\n"
                                              "    setNames(new Map(names).delete(k));\n"));
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "map operations lower: " + describe_errors(*fixture, lowered));
    if (!lowered) {
        return;
    }
    const std::string text = describe(*lowered);
    for (const char* callee : {"mapSet", "mapGet", "mapKeys", "mapDelete", "includes"}) {
        check(contains(text, std::string("\"callee\":\"") + callee + "\""),
              std::string("a ") + callee + " call: " + text);
    }
}

// Issue #1884: `key in map` lowers to `mapHas(map, key)`, the map's membership test.
void test_in_operator_lowers_to_map_has() {
    const auto fixture = parse(component_with("    if (k in m) { setN(1); }\n"));
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "map membership lowers: " + describe_errors(*fixture, lowered));
    if (!lowered) {
        return;
    }
    const std::string text = describe(*lowered);
    check(contains(text, "\"callee\":\"mapHas\""), "`in` is mapHas: " + text);
}

void test_literal_base_folds_into_one_map_literal() {
    const auto fixture =
        parse(component_with("    setNames(new Map().set(\"a\", \"1\").set(k, \"2\"));\n"));
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "a builder chain lowers: " + describe_errors(*fixture, lowered));
    if (!lowered) {
        return;
    }
    const std::string text = describe(*lowered);
    check(contains(text, "\"callee\":\"mapOf\"") && !contains(text, "\"callee\":\"mapSet\""),
          "the chain over an empty map is one mapOf: " + text);
}

// Issue #1533: `for (const k of Object.keys(m))` walks the map's keys and reads `m[k]` in the
// body. The loop source is the `mapKeys` call, which has no innermost list ref but a known
// `list<string>` type.
void test_map_keys_loop_source() {
    const auto fixture = parse(component_with("    for (const k of Object.keys(m)) {\n"
                                              "      setN(n + m[k]);\n"
                                              "    }\n"));
    const auto lowered = lower(*fixture);
    check(lowered.has_value(),
          "a loop over Object.keys lowers: " + describe_errors(*fixture, lowered));
    if (!lowered) {
        return;
    }
    const std::string text = describe(*lowered);
    check(text.find("forEach k of {\"kind\":\"call\",\"callee\":\"mapKeys\"") != std::string::npos,
          "the loop source is the mapKeys call: " + text);
    check(text.find("\"callee\":\"mapGet\"") != std::string::npos,
          "the body reads the map entry: " + text);
}

// Issue #1533: `Object.values(m)` is `mapValues`; a loop over a map reference wraps the source
// in `mapKeys` (direct iteration walks keys), and `Object.entries` has a named rejection.
void test_object_values_and_map_loop_sources() {
    const auto fixture = parse(component_with("    setN(length(Object.values(m)));\n"
                                              "    for (const v of Object.values(m)) { setN(v); }\n"
                                              "    for (const k of m) { setN(length(k)); }\n"));
    const auto lowered = lower(*fixture);
    check(lowered.has_value(),
          "Object.values and direct map loops lower: " + describe_errors(*fixture, lowered));
    if (!lowered) {
        return;
    }
    const std::string text = describe(*lowered);
    check(contains(text, "\"callee\":\"mapValues\""), "Object.values is mapValues: " + text);
    check(text.find("forEach v of {\"kind\":\"call\",\"callee\":\"mapValues\"") !=
              std::string::npos,
          "a loop over Object.values uses the mapValues source: " + text);
    check(text.find("forEach k of {\"kind\":\"call\",\"callee\":\"mapKeys\"") != std::string::npos,
          "a direct loop over a map uses the mapKeys source: " + text);
    check(text.find("{\"kind\":\"ref\",\"id\":\"state::m\"}") != std::string::npos,
          "the loop source reads the map state: " + text);
}

void test_object_entries_keeps_a_named_rejection() {
    const auto fixture = parse_raw(component_with("    setN(length(Object.entries(m)));\n"));
    const auto lowered = lower(*fixture);
    check(!lowered.has_value(), "Object.entries has no pair-list form");
    check(first_code(lowered) == "TESSERA_IR_UNSUPPORTED",
          "Object.entries is TESSERA_IR_UNSUPPORTED");
    const std::string errors = describe_errors(*fixture, lowered);
    check(errors.find("Object.entries") != std::string::npos &&
              errors.find("Object.keys") != std::string::npos,
          "the rejection names Object.entries and the Object.keys alternative: " + errors);
}

// Issue #1533: the destructured entry forms are the key walk plus `m[k]` reads.
void test_object_entries_destructured_forms() {
    const auto fixture = parse(component_with(
        "    for (const [key, value] of Object.entries(m)) { setN(value + length(key)); }\n"
        "    setN(Object.entries(m).map(([key, v], i) => v + i).reduce((t, x) => t + x, 0));\n"
        "    setN(m.size + names.size);\n"));
    const auto lowered = lower(*fixture);
    check(lowered.has_value(), "destructured entries lower: " + describe_errors(*fixture, lowered));
    if (!lowered) {
        return;
    }
    const std::string text = describe(*lowered);
    check(text.find("forEach key of {\"kind\":\"call\",\"callee\":\"mapKeys\"") !=
              std::string::npos,
          "the loop walks the keys: " + text);
    check(contains(text, "\"callee\":\"mapGet\""), "the value reads the entry: " + text);
    check(contains(text, "\"callee\":\"length\""), "`.size` is a length: " + text);
}

void test_entry_forms_that_stay_rejected() {
    const char* bodies[] = {
        "    for (const [a, b] of Object.values(m)) { setN(1); }\n",
        "    for (const [a, b, c] of Object.entries(m)) { setN(1); }\n",
        "    for (const [, b] of Object.entries(m)) { setN(b); }\n",
        "    setN(Object.entries(m).map(([, b]) => b).length);\n",
        "    setN(Object.entries(m).map(([a, b]) => [1].map(b => b)).length);\n",
        "    setN(Object.entries(m).map(([a, { b }]) => 1).length);\n",
    };
    for (const char* body : bodies) {
        const auto parsed = jsx::parse_module(component_with(body));
        check(!parsed.ok(), std::string("rejected at parse: ") + body);
    }
}

void test_string_literal_union_key() {
    const auto fixture = parse("type Trend = \"up\" | \"down\";\n"
                               "function A() {\n"
                               "  const [m, setM] = useState<Record<Trend, int>>({ \"up\": 1 });\n"
                               "  const go = () => { setM({ ...m, [\"down\"]: 2 }); };\n"
                               "  return <View onClick={go} />;\n"
                               "}\n");
    const auto lowered = lower(*fixture);
    check(lowered.has_value(),
          "a string-literal union key lowers: " + describe_errors(*fixture, lowered));
    if (!lowered) {
        return;
    }
    check(contains(describe(*lowered), "m map<string,int>"), "the union key is a string map key");
}

void test_unsupported_forms_stay_rejected() {
    check(has_code(
              jsx::parse_module("function A() {\n  const [m, s] = useState<Record<int, int>>({});\n"
                                "  return <View />;\n}"),
              "TESSERA_JSX_TYPE_MAP"),
          "a non-string key is TESSERA_JSX_TYPE_MAP");
    check(has_code(jsx::parse_module("function A() {\n  const [m, s] = useState<Record>({});\n"
                                     "  return <View />;\n}"),
                   "TESSERA_JSX_TYPE_MAP"),
          "a Record without arguments is TESSERA_JSX_TYPE_MAP");
    const auto fixture = parse_raw(component_with("    setN(m[0]);\n"));
    check(!lower(*fixture).has_value() || !fixture->analyzed.diagnostics.empty(),
          "indexing a map by a number literal stays rejected (ADR-134 keeps it for lists)");
}

} // namespace

int main() {
    test_state_types_and_initials();
    test_copy_write_and_reads();
    test_literal_base_folds_into_one_map_literal();
    test_in_operator_lowers_to_map_has();
    test_map_keys_loop_source();
    test_object_values_and_map_loop_sources();
    test_object_entries_keeps_a_named_rejection();
    test_object_entries_destructured_forms();
    test_entry_forms_that_stay_rejected();
    test_string_literal_union_key();
    test_unsupported_forms_stay_rejected();
    return finish("lowering map tests");
}
