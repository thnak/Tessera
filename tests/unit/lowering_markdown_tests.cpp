// SPDX-License-Identifier: MIT

// `<Markdown>` lowering (issue #1615, docs/specs/components/Markdown.md): the intrinsic carries its
// source, maps label to the accessible region name, prefixes the host class with `tmd`, and
// lowers onLink (payload string) arrows and setters.

#include "lowering_nodes_test_util.hpp"

#include <string>

namespace {

using namespace lowering_nodes_test;

void test_markdown_props_and_class() {
    const auto fixture = parse(component("", "<Markdown source=\"# Hi\" label=\"Notes\" "
                                             "className=\"extra\" />"));
    const auto result = lower(*fixture);
    check(result.has_value(), "Markdown lowers: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    const ir::Node& root = result->component.root;
    check_eq(std::string(node_kind(root)), "Markdown", "the node kind is Markdown");
    check_eq(expr_text(root.props.at("source").get()), "{\"kind\":\"literal\",\"value\":\"# Hi\"}",
             "source is lowered as a prop");
    check(root.props.find("label") == root.props.end(), "label is not left as a generic prop");
    check_eq(expr_text(root.props.at("aria-label").get()),
             "{\"kind\":\"literal\",\"value\":\"Notes\"}", "label becomes aria-label");
    check_eq(expr_text(root.props.at("className").get()),
             "{\"kind\":\"literal\",\"value\":\"tmd extra\"}", "className is prefixed with tmd");
}

void test_markdown_defaults_and_dynamic_class() {
    const auto fixture =
        parse(component("  const [cls, setCls] = useState<string>(\"x\");\n",
                        "<Markdown source={props.text} className={cls} />", "props: P"));
    const auto result = lower(*fixture);
    check(result.has_value(), "dynamic Markdown lowers: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    const ir::Node& root = result->component.root;
    check_eq(expr_text(root.props.at("aria-label").get()),
             "{\"kind\":\"literal\",\"value\":\"Document\"}", "label defaults to Document");
    check_eq(expr_text(root.props.at("className").get()),
             "{\"kind\":\"binary\",\"op\":\"+\",\"left\":{\"kind\":\"literal\",\"value\":"
             "\"tmd \"},\"right\":{\"kind\":\"ref\",\"id\":\"state::cls\"}}",
             "a dynamic className is prefixed with tmd");
}

void test_markdown_on_link_string_payload() {
    const auto fixture = parse(component("  const [url, setUrl] = useState<string>(\"\");\n",
                                         "<Markdown source=\"[x](https://example.test)\" "
                                         "onLink={(url) => setUrl(url)} />"));
    const auto result = lower(*fixture);
    check(result.has_value(), "onLink arrow lowers: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    const ir::Node& root = result->component.root;
    check_eq(root.events.at("onLink"), "handler::1", "onLink becomes a handler record");
    check(result->component.handlers.size() == 1, "one handler record");
    if (!result->component.handlers.empty()) {
        const ir::Handler& handler = result->component.handlers[0];
        check(handler.params.size() == 1 && handler.params[0].type == "string",
              "the onLink arrow parameter has the string payload type");
        check(handler.actions.size() == 1 && handler.actions[0].kind == ir::ActionKind::Set,
              "the arrow sets state");
    }

    const auto setter = parse(component("  const [url, setUrl] = useState<string>(\"\");\n",
                                        "<Markdown source=\"# T\" onLink={setUrl} />"));
    const auto setter_result = lower(*setter);
    check(setter_result.has_value(),
          "onLink setter reference lowers: " + describe_errors(*setter, setter_result));
    if (setter_result && !setter_result->component.handlers.empty()) {
        const ir::Handler& handler = setter_result->component.handlers[0];
        check(handler.params.size() == 1 && handler.params[0].type == "string",
              "the setter handler receives the string payload");
        check(handler.actions.size() == 1 &&
                  expr_text(handler.actions[0].value.get()) == "{\"kind\":\"ref\",\"id\":\"e\"}",
              "the setter stores the destination parameter");
    }
}

void test_markdown_rejections() {
    const auto missing = parse(component("", "<Markdown />"));
    check_eq(first_code(lower(*missing)), "TESSERA_JSX_PROP_REQUIRED", "source is required");

    const auto children = parse(component("", "<Markdown source=\"# T\">child</Markdown>"));
    check_eq(first_code(lower(*children)), "TESSERA_IR_UNSUPPORTED",
             "Markdown is a leaf and accepts no children");

    const auto bad_param = parse(component("  const [n, setN] = useState<int>(0);\n",
                                           "<Markdown source=\"# T\" onLink={(u) => setN(1)} />"));
    check(lower(*bad_param).has_value(), "an onLink handler may ignore its destination");

    const auto too_many =
        parse(component("  const [n, setN] = useState<int>(0);\n",
                        "<Markdown source=\"# T\" onLink={(a, b) => setN(1)} />"));
    check(!lower(*too_many).has_value(), "onLink takes at most one parameter");
}

} // namespace

int main() {
    test_markdown_props_and_class();
    test_markdown_defaults_and_dynamic_class();
    test_markdown_on_link_string_payload();
    test_markdown_rejections();
    return jsx_test::finish("lowering markdown");
}
