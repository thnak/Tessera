// SPDX-License-Identifier: MIT

// ADR-120 decision 5, docs/specs/dom-substitutes-v1.md section 3.1: a literal `querySelector`,
// `getElementById` or `closest` is resolved by the compiler against the JSX the component writes,
// and lowers to the same IR as the hand-written `useRef` + `ref={r}` it stands for. The scope is
// the component, an expression the compiler cannot decide is an error that names the supported
// forms, and a dynamic selector stays rejected.

#include "hook_expansion_test_util.hpp"

namespace {

using namespace hook_expansion_test;

std::string source(const std::string& body, const std::string& markup,
                   const std::string& before = "") {
    return "import { useState, useRef } from \"tessera\";\n" + before +
           "export function Q() {\n  const [on, setOn] = useState<bool>(false);\n" + body +
           "  return (\n" + markup + "  );\n}\n";
}

std::string first_report(const Pipeline& pipeline) {
    return first_diagnostic(pipeline);
}

// The query form and the hand-written form must lower to one IR.
void expect_same_ir(const std::string& queried, const std::string& by_hand,
                    const std::string& what) {
    const Pipeline query(queried, true);
    const Pipeline hand(by_hand, true);
    check(query.ok(), what + ": the query form is accepted: " + first_report(query));
    check(hand.ok(), what + ": the hand form is accepted: " + first_report(hand));
    const auto actual = query.lower();
    const auto expected = hand.lower();
    check(actual.has_value() && expected.has_value(), what + ": both lower");
    if (actual && expected) {
        check_eq(component_ir(*actual), component_ir(*expected), what + ": same IR");
    }
}

void test_class_and_id_queries_resolve() {
    expect_same_ir(
        source("  const title = document.querySelector(\".title\");\n",
               "    <View><Text className=\"title\">Hi</Text><Text>Other</Text></View>\n"),
        source(
            "  const title = useRef<Element>(null);\n",
            "    <View><Text className=\"title\" ref={title}>Hi</Text><Text>Other</Text></View>\n"),
        "querySelector by class");
    expect_same_ir(source("  const hero = document.getElementById(\"hero\");\n",
                          "    <View><View id=\"hero\"/><View id=\"other\"/></View>\n"),
                   source("  const hero = useRef<Element>(null);\n",
                          "    <View><View id=\"hero\" ref={hero}/><View id=\"other\"/></View>\n"),
                   "getElementById");
}

void test_combinators_and_document_order() {
    expect_same_ir(source("  const leaf = document.querySelector(\".card > .body .leaf\");\n",
                          "    <View>\n"
                          "      <View className=\"leaf\"/>\n"
                          "      <View className=\"card\"><View className=\"body\"><View><View "
                          "className=\"leaf\"/></View></View></View>\n"
                          "    </View>\n"),
                   source("  const leaf = useRef<Element>(null);\n",
                          "    <View>\n"
                          "      <View className=\"leaf\"/>\n"
                          "      <View className=\"card\"><View className=\"body\"><View><View "
                          "className=\"leaf\" ref={leaf}/></View></View></View>\n"
                          "    </View>\n"),
                   "descendant and child combinators skip the first .leaf");
    expect_same_ir(
        source("  const first = document.querySelector(\"view.row\");\n",
               "    <View><View className=\"row\"/><View className=\"row\"/></View>\n"),
        source("  const first = useRef<Element>(null);\n",
               "    <View><View className=\"row\" ref={first}/><View className=\"row\"/></View>\n"),
        "the first match in document order wins, a tag matches case-insensitively");
}

void test_closest_walks_up_from_a_ref() {
    expect_same_ir(
        source("  const leaf = document.querySelector(\".leaf\");\n"
               "  const card = leaf.closest(\".card\");\n",
               "    <View className=\"card\"><View><View className=\"leaf\"/></View></View>\n"),
        source("  const leaf = useRef<Element>(null);\n  const card = useRef<Element>(null);\n",
               "    <View className=\"card\" ref={card}><View><View className=\"leaf\" "
               "ref={leaf}/></View></View>\n"),
        "closest from a queried ref");
    expect_same_ir(
        source("  const leaf = useRef<Element>(null);\n  const card = leaf.closest(\".card\");\n",
               "    <View className=\"card\"><View className=\"leaf\" ref={leaf}/></View>\n"),
        source("  const leaf = useRef<Element>(null);\n  const card = useRef<Element>(null);\n",
               "    <View className=\"card\" ref={card}><View className=\"leaf\" "
               "ref={leaf}/></View>\n"),
        "closest from an explicit useRef");
}

void test_the_scope_is_the_component() {
    // A node passed as children of another component belongs to the component that wrote it.
    const std::string shell = "export function Shell({ children }: { children: Children }) {\n"
                              "  return <View>{children}</View>;\n}\n";
    expect_same_ir(source("  const slot = document.querySelector(\".slot\");\n",
                          "    <Shell><Text className=\"slot\">x</Text></Shell>\n", shell),
                   source("  const slot = useRef<Element>(null);\n",
                          "    <Shell><Text className=\"slot\" ref={slot}>x</Text></Shell>\n",
                          shell),
                   "children belong to the writer");
    // Another component's template is not visible.
    const Pipeline other(
        "import { useState, useRef } from \"tessera\";\n"
        "export function Inner() {\n  return <View className=\"inside\"/>;\n}\n"
        "export function Outer() {\n  const x = document.querySelector(\".inside\");\n"
        "  return <View><Inner/></View>;\n}\n",
        true);
    check(!other.ok() && first_report(other).find("TESSERA_JSX_SUBSET_DOM") == 0 &&
              first_report(other).find("no element of this component") != std::string::npos,
          "a class inside another component is not found: " + first_report(other));
    // A list item is many nodes, which no single ref can name.
    const Pipeline looped(
        source("  const row = document.querySelector(\".row\");\n",
               "    <View>{[1, 2].map((n) => <View key={n} className=\"row\"/>)}</View>\n"),
        true);
    check(!looped.ok(), "an element of a list loop is not a query target: " + first_report(looped));
}

void test_what_cannot_be_decided_is_an_error() {
    const Pipeline none(source("  const x = document.querySelector(\".missing\");\n",
                               "    <View className=\"present\"/>\n"),
                        true);
    const std::string none_report = first_report(none);
    check(none_report.find("TESSERA_JSX_SUBSET_DOM") == 0 &&
              none_report.find("no element of this component matches") != std::string::npos,
          "no match: " + none_report);
    check(none.sink != nullptr && !none.sink->diagnostics().empty() &&
              none.sink->diagnostics().front().suggestion.find("tags, #ids and .classes") !=
                  std::string::npos,
          "the hint names the supported forms");

    const Pipeline dynamic_class(source("  const x = document.querySelector(\".on\");\n",
                                        "    <View className={on ? \"on\" : \"off\"}/>\n"),
                                 true);
    check(first_report(dynamic_class).find("cannot be decided at build time") != std::string::npos,
          "a dynamic className is undecidable: " + first_report(dynamic_class));

    const Pipeline unsupported(
        source("  const x = document.querySelector(\"a[href]\");\n", "    <View/>\n"), true);
    check(first_report(unsupported).find("is not a form the compiler resolves") !=
              std::string::npos,
          "an attribute selector is not resolved: " + first_report(unsupported));

    const Pipeline has_ref(
        source("  const a = useRef<Element>(null);\n  const x = document.querySelector(\".t\");\n",
               "    <View><Text className=\"t\" ref={a}>x</Text></View>\n"),
        true);
    check(first_report(has_ref).find("already has a `ref`") != std::string::npos,
          "an element with a ref cannot take a second: " + first_report(has_ref));
}

void test_a_dynamic_selector_stays_rejected() {
    const Pipeline pipeline(
        "import { useState, useRef } from \"tessera\";\n"
        "export function Q({ sel }: { sel: string }) {\n  const x = document.querySelector(sel);\n"
        "  return <View/>;\n}\n",
        true);
    const std::string report = first_report(pipeline);
    check(!pipeline.ok() && report.find("TESSERA_JSX_SUBSET_DOM") == 0, "rejected: " + report);
    check(pipeline.sink != nullptr && !pipeline.sink->diagnostics().empty() &&
              pipeline.sink->diagnostics().front().suggestion.find("a literal selector") !=
                  std::string::npos,
          "the hint names the literal form");
}

} // namespace

int main() {
    test_class_and_id_queries_resolve();
    test_combinators_and_document_order();
    test_closest_walks_up_from_a_ref();
    test_the_scope_is_the_component();
    test_what_cannot_be_decided_is_an_error();
    test_a_dynamic_selector_stays_rejected();
    return failures == 0 ? 0 : 1;
}
