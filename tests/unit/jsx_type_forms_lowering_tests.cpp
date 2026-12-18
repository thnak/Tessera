// SPDX-License-Identifier: MIT

// ADR-058 typing rule 1 (#547): the TypeScript spellings a port writes lower to the same IR as the
// plain forms they stand for, so the IR (irVersion 1) and both codegen targets, which read only the
// IR, are unchanged. Each case lowers a component twice and compares the component text.

#include "lowering_module_test_util.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>

namespace {

using namespace lowering_module_test;

std::string lowered(const std::string& source) {
    const auto fixture = parse_file("ui/Page.tsx", source);
    const auto result = lowering::lower_module(fixture->module_source(), "demo");
    check(result.has_value(), "the component lowers");
    if (!result) {
        tessera::testing::err() << "  error: " << first_message(result) << "\n";
        return {};
    }
    const ir::Component* page = find_component(*result, "Page");
    check(page != nullptr, "the Page component is present");
    if (page == nullptr) {
        return {};
    }
    // Source spans differ with the length of the declarations above the component; the IR does not.
    std::string text = describe_component(*page);
    const auto cut = text.find("\"source\"");
    return cut == std::string::npos ? text : text.substr(0, cut);
}

const std::string kBody =
    "function Page(props: Props) {\n"
    "  const [maybe, setMaybe] = useState<string | null>(null);\n"
    "  return <View><Text>{maybe ?? props.label}</Text><Text>{props.tone}</Text></View>;\n"
    "}\n";
const std::string kImports = "import { View, Text, useState } from \"tessera\";\n";

void test_sugar_lowers_to_the_plain_form() {
    const std::string sugar = kImports +
                              "enum Tone { Warm = \"warm\", Cool = \"cool\" }\n"
                              "const THEMES = { dark: \"d\", light: \"l\" } as const;\n"
                              "type Theme = typeof THEMES[keyof typeof THEMES];\n"
                              "interface Base { label: string; tone: Tone; extra: int }\n"
                              "type Props = Omit<Partial<Base>, \"extra\"> & { theme: Theme };\n" +
                              kBody;
    const std::string plain = kImports +
                              "type Tone = \"warm\" | \"cool\";\n"
                              "type Theme = \"d\" | \"l\";\n"
                              "type Props = { label?: string; tone?: Tone; theme: Theme };\n" +
                              kBody;
    const std::string a = lowered(sugar);
    check(!a.empty(), "the sugar form lowers to a component");
    check_eq(a, lowered(plain),
             "interface, enum, as const, utility types and ?? lower to the plain IR");
}

void test_homogeneous_tuple_lowers_as_an_array() {
    const auto tuple_reduced = [](const char* type) {
        const auto fixture =
            parse_file("ui/Page.tsx", std::string("function Page({ ends }: { ends: ") + type +
                                          " }) {\n"
                                          "  return <Text>{ends[0]}</Text>;\n"
                                          "}\n");
        const auto result = lowering::lower_module(fixture->module_source(), "demo");
        check(result.has_value(), "the tuple component lowers");
        if (!result) {
            tessera::testing::err() << "  error: " << first_message(result) << "\n";
            return std::string();
        }
        const ir::Component* page = find_component(*result, "Page");
        check(page != nullptr, "the Page component is present");
        if (page == nullptr || page->props.size() != 1) {
            return std::string("<bad props>");
        }
        return page->props.front().type;
    };
    check_eq(tuple_reduced("[string, string]"), tuple_reduced("string[]"),
             "a homogeneous tuple lowers to the same list type as its array spelling");
    check_eq(tuple_reduced("[string, string]"), "list<string>", "the tuple prop is list<string>");
}

// Issue #1884: an `as T` assertion is dropped and a contextual `type` prop name lowers like any
// other binding.
void test_assertions_and_contextual_type_lower_like_plain() {
    const std::string asserted = kImports +
                                 "type Props = { type?: string; label: string };\n"
                                 "function Page({ type = \"button\", label }: Props) {\n"
                                 "  return <View><Text>{type}{label as string}</Text></View>;\n"
                                 "}\n";
    const std::string plain = kImports + "type Props = { type?: string; label: string };\n"
                                         "function Page({ type = \"button\", label }: Props) {\n"
                                         "  return <View><Text>{type}{label}</Text></View>;\n"
                                         "}\n";
    check_eq(lowered(asserted), lowered(plain),
             "a dropped assertion and a contextual `type` binding lower to the plain IR");
}

// Issue #1884: `(typeof X)[number]` and `keyof typeof X` lower as the union / string aliases they
// stand for, and a string-literal union `Record` key lowers as `map<string,V>`.
void test_typeof_queries_and_record_key_alias_lower_like_plain() {
    const std::string sugar =
        kImports +
        "const screens = [\"a\", \"b\"] as const;\n"
        "const presets: Record<string, string> = { \"x\": \"y\" };\n"
        "type Screen = (typeof screens)[number];\n"
        "type PresetKey = keyof typeof presets;\n"
        "type Props = { screen: Screen; unit: PresetKey; values: Record<Screen, int> };\n"
        "function Page({ screen, unit, values }: Props) {\n"
        "  return <View><Text>{screen}{unit}</Text></View>;\n"
        "}\n";
    const std::string plain =
        kImports +
        "const screens = [\"a\", \"b\"] as const;\n"
        "const presets: Record<string, string> = { \"x\": \"y\" };\n"
        "type Screen = \"a\" | \"b\";\n"
        "type PresetKey = string;\n"
        "type Props = { screen: Screen; unit: PresetKey; values: Record<string, int> };\n"
        "function Page({ screen, unit, values }: Props) {\n"
        "  return <View><Text>{screen}{unit}</Text></View>;\n"
        "}\n";
    check_eq(lowered(sugar), lowered(plain),
             "typeof queries and a string-literal union key lower to the plain IR");
}

// Issue #1884: a generic props alias instantiated with a concrete type lowers to the same prop
// records as the object type written out by hand.
void test_generic_props_alias_lowers_like_plain() {
    const std::string sugar = kImports + "type Box<T> = { value: T; label: string; };\n"
                                         "function Page({ value, label }: Box<int>) {\n"
                                         "  return <View><Text>{label}{value}</Text></View>;\n"
                                         "}\n";
    const std::string plain = kImports + "type Box<T> = { value: T; label: string; };\n"
                                         "type PageProps = { value: int; label: string; };\n"
                                         "function Page({ value, label }: PageProps) {\n"
                                         "  return <View><Text>{label}{value}</Text></View>;\n"
                                         "}\n";
    check_eq(lowered(sugar), lowered(plain),
             "a generic props alias instance lowers to the same IR as the concrete object type");
}

void test_rejections_carry_the_fix() {
    const auto fixture = parse_file_raw("ui/Bad.tsx", "interface P extends Q { a: int }\n");
    check(!fixture->parsed.ok(), "interface extends is rejected");
    check(fixture->parsed.diagnostics.front().suggestion.find("members") != std::string::npos,
          "the diagnostic carries the fix");
}

} // namespace

int main() {
    test_sugar_lowers_to_the_plain_form();
    test_homogeneous_tuple_lowers_as_an_array();
    test_assertions_and_contextual_type_lower_like_plain();
    test_typeof_queries_and_record_key_alias_lower_like_plain();
    test_generic_props_alias_lowers_like_plain();
    test_rejections_carry_the_fix();
    return finish("jsx type forms lowering tests");
}
