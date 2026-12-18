// SPDX-License-Identifier: MIT

// ADR-139 / element-transitions-v1 section 4.1: `viewTransitionName` lowers to an inline
// `view-transition-name` style declaration (string literal or string expression), and
// `<SharedElement name={...}>` is library sugar for a `View` with that declaration plus the
// `shared` part. Conflicts and malformed names are diagnosed.

#include "lowering_nodes_test_util.hpp"

#include <string>

namespace {

using namespace lowering_nodes_test;

std::string style_of(const ir::Node& node, const char* property) {
    const auto found = node.style.find(property);
    return found == node.style.end() ? std::string("<unset>") : expr_text(found->second.get());
}

std::string prop_of(const ir::Node& node, const char* property) {
    const auto found = node.props.find(property);
    return found == node.props.end() ? std::string("<unset>") : expr_text(found->second.get());
}

std::string literal(const char* value) {
    return std::string("{\"kind\":\"literal\",\"value\":\"") + value + "\"}";
}

void test_view_transition_name_attribute() {
    const auto fixture =
        parse(component("  const [name, setName] = useState<string>(\"card\");\n",
                        "<View>\n"
                        "  <View viewTransitionName=\"photo\" />\n"
                        "  <View viewTransitionName={name} />\n"
                        "  <Image viewTransitionName=\"hero\" src=\"hero.png\" />\n"
                        "  <View style={{ viewTransitionName: \"styled\" }} />\n"
                        "</View>"));
    const auto result = lower(*fixture);
    check(result.has_value(),
          "viewTransitionName lowers on intrinsic elements: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    const ir::Node& root = result->component.root;
    check(root.children.size() == 4, "four children lowered");
    if (root.children.size() != 4) {
        return;
    }
    check(style_of(root.children[0], "view-transition-name") == literal("photo"),
          "a string literal becomes the style declaration");
    check(style_of(root.children[1], "view-transition-name") ==
              "{\"kind\":\"ref\",\"id\":\"state::name\"}",
          "an expression becomes the style value expression");
    check_eq(std::string(node_kind(root.children[2])), "Image", "Image keeps its kind");
    check(style_of(root.children[2], "view-transition-name") == literal("hero"),
          "viewTransitionName works on Image");
    check(style_of(root.children[3], "view-transition-name") == literal("styled"),
          "the style object key viewTransitionName maps to the CSS property");

    // A spread object property follows the same route.
    const auto spread = parse(component("  const [name, setName] = useState<string>(\"card\");\n",
                                        "<View {...{ viewTransitionName: name }} />"));
    const auto spread_result = lower(*spread);
    check(spread_result.has_value(),
          "a spread viewTransitionName lowers: " + describe_errors(*spread, spread_result));
    if (spread_result) {
        check(style_of(spread_result->component.root, "view-transition-name") ==
                  "{\"kind\":\"ref\",\"id\":\"state::name\"}",
              "spread viewTransitionName sets the inline declaration");
    }
}

void test_shared_element_sugar() {
    const auto fixture = parse(component(
        "  const [name, setName] = useState<string>(\"title\");\n",
        "<View>\n"
        "  <SharedElement name=\"title\"><Text>Hello</Text></SharedElement>\n"
        "  <SharedElement name={name} part=\"header extra\"><Text>Hi</Text></SharedElement>\n"
        "  <SharedElement name=\"card\" className=\"hero\" />\n"
        "</View>"));
    const auto result = lower(*fixture);
    check(result.has_value(), "<SharedElement> lowers: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    const ir::Node& root = result->component.root;
    check(root.children.size() == 3, "each SharedElement lowers to one View node");
    if (root.children.size() != 3) {
        return;
    }
    const ir::Node& first = root.children[0];
    check_eq(std::string(node_kind(first)), "View", "SharedElement is a View");
    check(style_of(first, "view-transition-name") == literal("title"),
          "name sets view-transition-name");
    check(prop_of(first, "part") == literal("shared"), "part defaults to shared");
    check(first.children.size() == 1 && std::string(node_kind(first.children[0])) == "Text",
          "children lower inside the View");

    const ir::Node& second = root.children[1];
    check(style_of(second, "view-transition-name") == "{\"kind\":\"ref\",\"id\":\"state::name\"}",
          "name accepts a string expression");
    check(prop_of(second, "part") == literal("shared header extra"),
          "an explicit part is kept after shared");

    const ir::Node& third = root.children[2];
    check(prop_of(third, "part") == literal("shared"), "a childless SharedElement still works");
    check(prop_of(third, "className") == literal("hero"), "other attributes pass through");
}

void test_rejections() {
    {
        const auto fixture =
            parse_raw(component("", "<SharedElement><Text>x</Text></SharedElement>"));
        const auto result = lower(*fixture);
        check(!result.has_value() && first_code(result) == "TESSERA_IR_UNSUPPORTED",
              "SharedElement without name is rejected");
    }
    {
        const auto fixture = parse_raw(component("", "<SharedElement name=\"a\" name=\"b\" />"));
        const auto result = lower(*fixture);
        check(!result.has_value() && first_code(result) == "TESSERA_IR_MALFORMED",
              "a duplicate name attribute is rejected");
    }
    {
        const auto fixture = parse_raw(component("", "<SharedElement name={true} />"));
        const auto result = lower(*fixture);
        check(!result.has_value() && first_code(result) == "TESSERA_IR_UNSUPPORTED",
              "a non-string name is rejected");
    }
    {
        const auto fixture =
            parse_raw(component("", "<SharedElement name=\"a\" part={part} />", "props: P"));
        const auto result = lower(*fixture);
        check(!result.has_value() && first_code(result) == "TESSERA_IR_UNSUPPORTED",
              "a non-literal SharedElement part is rejected");
    }
    {
        const auto fixture = parse_raw(
            component("", "<SharedElement name=\"a\" style={{ viewTransitionName: \"b\" }} />"));
        const auto result = lower(*fixture);
        check(!result.has_value() && first_code(result) == "TESSERA_JSX_PROP_CONFLICT",
              "SharedElement name conflicts with style.viewTransitionName");
    }
    {
        const auto fixture = parse_raw(component(
            "", "<View viewTransitionName=\"a\" style={{ viewTransitionName: \"b\" }} />"));
        const auto result = lower(*fixture);
        check(!result.has_value() && first_code(result) == "TESSERA_JSX_PROP_CONFLICT",
              "viewTransitionName attribute conflicts with the style object");
    }
    {
        const auto fixture = parse_raw(component("", "<View viewTransitionName={3} />"));
        const auto result = lower(*fixture);
        check(!result.has_value() && first_code(result) == "TESSERA_IR_UNSUPPORTED",
              "a numeric viewTransitionName is rejected");
    }
    {
        const auto fixture = parse_raw(component("", "<View viewTransitionName />"));
        const auto result = lower(*fixture);
        check(!result.has_value() && first_code(result) == "TESSERA_IR_UNSUPPORTED",
              "a flag viewTransitionName is rejected");
    }
}

} // namespace

int main() {
    test_view_transition_name_attribute();
    test_shared_element_sugar();
    test_rejections();
    return finish("lowering shared element tests");
}
