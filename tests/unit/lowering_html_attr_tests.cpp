// SPDX-License-Identifier: MIT

// The HTML attribute rewrites of `input` and `img` (html-aliases.md sections 3.2 and 3.4; issue
// #606): `type` becomes `secure`/`inputMode`, `width`/`height` become the inline style.

#include "lowering_nodes_test_util.hpp"

#include <string>
#include <string_view>

namespace {

using namespace lowering_nodes_test;

std::string literal(std::string_view value) {
    return "{\"kind\":\"literal\",\"value\":" + std::string(value) + "}";
}

std::string code_of(std::string_view jsx) {
    const auto fixture = parse(component("", std::string(jsx)));
    const auto result = lower(*fixture);
    return result ? std::string() : std::string(first_code(result));
}

void test_input_type() {
    const auto password = parse(component("", "<input type=\"password\" />"));
    const auto secured = lower(*password);
    check(secured.has_value(), "password lowers: " + describe_errors(*password, secured));
    if (secured) {
        const ir::Node& node = secured->component.root;
        check_eq(expr_text(node.props.at("secure").get()), literal("true"), "password is secure");
        check(node.props.find("type") == node.props.end(), "`type` is removed");
    }
    const auto number = parse(component("", "<input type=\"number\" />"));
    const auto numeric = lower(*number);
    check(numeric.has_value(), "number lowers");
    if (numeric) {
        check_eq(expr_text(numeric->component.root.props.at("inputMode").get()),
                 literal("\"numeric\""), "number injects the numeric input mode");
    }
    const auto plain = parse(component("", "<input type=\"text\" />"));
    check(lower(*plain).has_value(), "text is the default and is dropped");
    check_eq(code_of("<input type=\"color\" />"), "TESSERA_JSX_SUBSET_HTML_INPUT_TYPE",
             "an unsupported type is named");
    check_eq(code_of("<input type={kind} />"), "TESSERA_JSX_PROP_NOT_LITERAL",
             "`type` is a literal");
}

void test_img_size() {
    const auto fixture =
        parse(component("", "<img src=\"a.png\" alt=\"\" width={64} height=\"50%\" />"));
    const auto result = lower(*fixture);
    check(result.has_value(), "img lowers: " + describe_errors(*fixture, result));
    if (result) {
        const ir::Node& node = result->component.root;
        check_eq(expr_text(node.style.at("width").get()), literal("\"64px\""), "a number is dp");
        check_eq(expr_text(node.style.at("height").get()), literal("\"50%\""), "a unit is kept");
    }
    check_eq(code_of("<img src=\"a.png\" alt=\"\" width=\"10\" style={{ width: 5 }} />"),
             "TESSERA_JSX_PROP_CONFLICT", "attribute before style conflicts");
    check_eq(code_of("<img src=\"a.png\" alt=\"\" style={{ height: 5 }} height={1} />"),
             "TESSERA_JSX_PROP_CONFLICT", "attribute after style conflicts");
}

} // namespace

int main() {
    test_input_type();
    test_img_size();
    return finish("lowering html attribute tests");
}
