// SPDX-License-Identifier: MIT

// Document tags (issue #1209, ADR-059 group C): `html`, `head`, `body`, `meta`, `link` and `base`
// are accepted with TESSERA_JSX_HTML_DOCUMENT_TAG and no effect, their children passing through;
// `noscript`, `template` and `slot` are rejected with a reason and `title`/`style` stay planned.

#include "lowering_nodes_test_util.hpp"

#include <string>

namespace {

using namespace lowering_nodes_test;

void test_wrapper_tags_pass_children_through() {
    const auto fixture =
        parse(component("", "<html><body><View><Text>hi</Text></View></body></html>", "props: P"));
    const auto result = lower(*fixture);
    check(result.has_value(), "html/body wrappers lower: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    const ir::Node& root = result->component.root;
    check_eq(std::string(node_kind(root)), "View",
             "the wrappers add no node: the root is the View");
    check(root.children.size() == 1, "the View keeps its child");
    check(result->warnings.size() == 2, "one warning per document tag");
    if (result->warnings.size() != 2) {
        return;
    }
    check_eq(std::string(result->warnings[0].code), "TESSERA_JSX_HTML_DOCUMENT_TAG", "the code");
    check(result->warnings[0].severity == jsx::Severity::Warning, "it is a warning");
    check_eq(result->warnings[0].message,
             "`<html>` has no effect inside a component; its children are kept", "the message");
    check_eq(std::string(fixture->map.slice(result->warnings[0].span.span)), "html", "the span");
    check_eq(result->warnings[1].message,
             "`<body>` has no effect inside a component; its children are kept", "the body note");
}

void test_void_tags_inside_a_node() {
    const auto fixture = parse(
        component("",
                  "<View><meta charSet=\"utf-8\" /><link rel=\"stylesheet\" /><base /><head></head>"
                  "<Text>x</Text></View>",
                  "props: P"));
    const auto result = lower(*fixture);
    check(result.has_value(), "void document tags lower: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    check(result->component.root.children.size() == 1, "only the Text child is a node");
    check(result->warnings.size() == 4, "meta, link, base and head each warn once");
}

void test_other_tags_keep_their_status() {
    const struct {
        const char* source;
        const char* message;
    } cases[] = {
        {"<noscript/>",
         "HTML tag `<noscript>` is not supported: there is no scripting-disabled state to render "
         "for (ADR-059)"},
        {"<slot/>",
         "HTML tag `<slot>` is not supported: it is the shadow-DOM slot; a component takes its "
         "content as `children` (ADR-059)"},
        {"<title/>", "HTML tag `<title>` is not supported yet (planned, #1209)"},
    };
    for (const auto& item : cases) {
        const auto fixture = parse(component("", item.source, "props: P"));
        const auto result = lower(*fixture);
        check(!result.has_value() && !result.error().empty(),
              std::string(item.source) + " is refused");
        if (result || result.error().empty()) {
            continue;
        }
        check_eq(std::string(result.error().front().code), "TESSERA_JSX_SUBSET_HTML_TAG",
                 "the refusal code");
        check_eq(result.error().front().message, item.message, "the refusal message");
    }
}

} // namespace

int main() {
    test_wrapper_tags_pass_children_through();
    test_void_tags_inside_a_node();
    test_other_tags_keep_their_status();
    return finish("lowering_document_tag");
}
