// SPDX-License-Identifier: MIT

// `a href` and `label htmlFor` (issue #542, ADR-059 group B, html-aliases.md section 3.5): the
// rewrite to `aria-href` / `aria-for`, the Tab stop a link gets, the `target`/`rel` values a port
// writes everywhere, and the refusals (dynamic or oversize values, an inline span).

#include "lowering_nodes_test_util.hpp"

#include <string>

namespace {

using namespace lowering_nodes_test;

std::string literal_of(const char* text) {
    return std::string("{\"kind\":\"literal\",\"value\":\"") + text + "\"}";
}

void test_link_node() {
    const auto fixture =
        parse(component("", "<a href=\"/settings\" id=\"s\">Settings</a>", "props: P"));
    const auto result = lower(*fixture);
    check(result.has_value(), "a link node lowers: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    const ir::Node& link = result->component.root;
    check_eq(std::string(node_kind(link)), "Text", "an anchor is a Text");
    check_eq(expr_text(link.props.at("aria-href").get()), literal_of("/settings"), "href");
    check_eq(expr_text(link.props.at("role").get()), literal_of("link"), "role link");
    check(link.props.count("tabIndex") == 1, "a link is a Tab stop");
    check(link.props.count("href") == 0, "the attribute is renamed, not kept");
}

void test_link_forms() {
    const auto external = parse(component("",
                                          "<a href={\"https://example.com/docs\"} "
                                          "target=\"_blank\" rel=\"noopener noreferrer\">d</a>",
                                          "props: P"));
    const auto result = lower(*external);
    check(result.has_value(), "an external link lowers: " + describe_errors(*external, result));
    if (result) {
        check_eq(expr_text(result->component.root.props.at("aria-href").get()),
                 literal_of("https://example.com/docs"), "an expression string literal works");
        check(result->component.root.props.count("target") == 0 &&
                  result->component.root.props.count("rel") == 0,
              "target and rel are dropped");
    }

    const auto explicit_tab =
        parse(component("", "<a href=\"/x\" tabIndex={-1}>x</a>", "props: P"));
    const auto kept = lower(*explicit_tab);
    check(kept.has_value() && expr_text(kept->component.root.props.at("tabIndex").get()) ==
                                  "{\"kind\":\"literal\",\"value\":-1}",
          "an explicit tabIndex wins over the injected one");
}

void test_label_for() {
    const auto fixture = parse(
        component("", "<View><label htmlFor=\"agree\">I agree</label><input id=\"agree\"/></View>",
                  "props: P"));
    const auto result = lower(*fixture);
    check(result.has_value(), "a label lowers: " + describe_errors(*fixture, result));
    if (!result || result->component.root.children.size() != 2) {
        return;
    }
    const ir::Node& label = result->component.root.children[0];
    check_eq(expr_text(label.props.at("aria-for").get()), literal_of("agree"), "htmlFor");
    check(label.props.count("tabIndex") == 0, "a label is not a Tab stop");
}

void test_dynamic_label_for() {
    const auto fixture = parse(component(
        "", "<View><label htmlFor={props.id}>L</label><input id={props.id}/></View>", "props: P"));
    const auto result = lower(*fixture);
    check(result.has_value(), "a dynamic htmlFor lowers: " + describe_errors(*fixture, result));
    if (result && !result->component.root.children.empty()) {
        check(result->component.root.children[0].props.count("aria-for") == 1,
              "the dynamic id rides the aria-for pair");
    }
}

void test_span_link_and_label() {
    const auto fixture = parse(component("",
                                         "<Text>see <a href=\"/x\" onClick={() => {}}>docs</a> or "
                                         "<label htmlFor=\"c\">it</label></Text>",
                                         "props: P"));
    const auto result = lower(*fixture);
    check(result.has_value(),
          "href and htmlFor on spans lower: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    const ir::Node* link = nullptr;
    const ir::Node* label = nullptr;
    for (const ir::Node& child : result->component.root.children) {
        if (child.props.count("aria-href") == 1) {
            link = &child;
        }
        if (child.props.count("aria-for") == 1) {
            label = &child;
        }
    }
    check(link != nullptr && label != nullptr, "both spans carry their pair");
    if (link != nullptr) {
        check_eq(expr_text(link->props.at("aria-href").get()), literal_of("/x"), "span href");
        check(link->props.count("tabIndex") == 1, "a span link is a Tab stop, as in a browser");
        check_eq(expr_text(link->props.at("role").get()), literal_of("link"), "span role link");
    }
    if (label != nullptr) {
        check_eq(expr_text(label->props.at("aria-for").get()), literal_of("c"), "span htmlFor");
    }
}

void test_dynamic_href() {
    const auto node = parse(component("  const [u, setU] = useState<string>(\"/a\");\n",
                                      "<a href={u}>x</a>", "props: P"));
    const auto result = lower(*node);
    check(result.has_value(), "a dynamic href lowers: " + describe_errors(*node, result));
    if (result) {
        check(result->component.root.props.count("aria-href") == 1, "the URL rides aria-href");
        check(result->component.root.props.count("tabIndex") == 1, "a dynamic link is a Tab stop");
    }

    const auto span = parse(component("  const [u, setU] = useState<string>(\"/a\");\n",
                                      "<Text>see <a href={u}>this</a></Text>", "props: P"));
    const auto span_result = lower(*span);
    check(span_result.has_value(),
          "a dynamic href on a span lowers: " + describe_errors(*span, span_result));
    if (span_result) {
        bool found = false;
        for (const ir::Node& child : span_result->component.root.children) {
            if (child.props.count("aria-href") == 1) {
                found = true;
                check(child.props.count("tabIndex") == 1, "a dynamic span link is a Tab stop");
            }
        }
        check(found, "the span carries the dynamic aria-href");
    }
}

void test_refusals() {
    const auto empty = parse(component("", "<a href=\"\">x</a>", "props: P"));
    check(!lower(*empty).has_value(), "an empty href is refused");

    const auto long_href = parse(component(
        "", "<a href=\"https://example.com/" + std::string(120, 'a') + "\">x</a>", "props: P"));
    check(lower(*long_href).has_value(), "a 150 byte href lowers: the aria-href pair keeps 2048");

    const auto too_long = parse(component(
        "", "<a href=\"https://example.com/" + std::string(2100, 'a') + "\">x</a>", "props: P"));
    check(!lower(*too_long).has_value(), "an href past 2048 bytes is refused, not truncated");

    const auto bad_target =
        parse(component("", "<a href=\"/x\" target=\"popup\">x</a>", "props: P"));
    check_eq(first_code(lower(*bad_target)), "TESSERA_JSX_SUBSET_HTML_ATTR",
             "an unknown target is an HTML_ATTR error");

    const auto download = parse(component("", "<a href=\"/x\" download>x</a>", "props: P"));
    check(!lower(*download).has_value(), "download stays unsupported");

    const auto capital = parse(component("", "<Text href=\"/x\">x</Text>", "props: P"));
    check(!lower(*capital).has_value(), "the rewrite is for the lowercase tag only (rule 4)");
}

void test_prop_named_like_an_intrinsic() {
    // A destructured prop called `label` is a local binding, and local bindings are how a dynamic
    // component tag resolves. It must not shadow the intrinsic `<label>`: a lowercase JSX tag is
    // always an intrinsic, so `<label>` stays a label and `{label}` is the prop's text.
    const auto fixture =
        parse(component("", "<View><label htmlFor={id}>{label}</label><input id={id}/></View>",
                        "{ id, label }: { id: string; label: string }"));
    const auto result = lower(*fixture);
    check(result.has_value(),
          "a prop named `label` does not turn <label> into a dynamic component: " +
              describe_errors(*fixture, result));
    if (result && !result->component.root.children.empty()) {
        check_eq(std::string(node_kind(result->component.root.children[0])), "Text",
                 "the intrinsic label lowers as a label");
    }
}

} // namespace

int main() {
    test_link_node();
    test_link_forms();
    test_label_for();
    test_dynamic_label_for();
    test_span_link_and_label();
    test_dynamic_href();
    test_refusals();
    test_prop_named_like_an_intrinsic();
    return finish("lowering_links_labels");
}
