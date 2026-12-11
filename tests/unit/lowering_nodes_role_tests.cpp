// SPDX-License-Identifier: MIT

// The `role` attribute is an expression prop (Item's `as`, FR6), split from
// lowering_nodes_tests.cpp by size: a conditional over state lowers as the conditional, and a
// literal spelling is unchanged in both JSX forms.

#include "lowering_nodes_test_util.hpp"

namespace lowering_nodes_role_test {

using namespace lowering_nodes_test;

// Nothing validates the token
// at lowering — the token list is the schema's suggestion, a runtime value outside it degrades to
// the generic role in the accessibility tree, and the landmark spellings the library writes
// (`banner`, `toolbar`, ...) are outside the 38 tokens yet must keep lowering.
void test_role_expression_and_literal_forms() {
    const auto conditional =
        parse(component("  const [kind, setKind] = useState<string>(\"row\");\n",
                        "<View role={kind === \"option\" ? \"option\" : \"listitem\"} onClick={() "
                        "=> setKind(\"option\")} "
                        "/>"));
    const auto conditional_result = lower(*conditional);
    check(conditional_result.has_value(),
          "an expression role lowers: " + describe_errors(*conditional, conditional_result));
    if (conditional_result) {
        const ir::Node& root = conditional_result->component.root;
        const auto found = root.props.find("role");
        check(found != root.props.end() && found->second &&
                  found->second->kind == ir::ExprKind::Conditional,
              "the role is the conditional expression");
        if (found != root.props.end() && found->second) {
            check_eq(
                expr_text(found->second.get()),
                "{\"kind\":\"conditional\",\"test\":{\"kind\":\"binary\",\"op\":\"==\","
                "\"left\":{\"kind\":\"ref\",\"id\":\"state::kind\"},\"right\":{\"kind\":"
                "\"literal\",\"value\":\"option\"}},\"then\":{\"kind\":\"literal\","
                "\"value\":\"option\"},\"else\":{\"kind\":\"literal\",\"value\":\"listitem\"}}",
                "the role conditional keeps both branches");
        }
    }

    const auto literal_in_braces = parse(component("", "<View role={\"option\"} />"));
    const auto literal_result = lower(*literal_in_braces);
    check(literal_result.has_value(), "a literal role in braces lowers");
    if (literal_result) {
        check_eq(expr_text(literal_result->component.root.props.at("role").get()),
                 "{\"kind\":\"literal\",\"value\":\"option\"}",
                 "a literal role in braces is the literal");
    }

    const auto unknown = parse(component("", "<View role=\"widget\" />"));
    const auto unknown_result = lower(*unknown);
    check(unknown_result.has_value(), "a role outside the token list still lowers: " +
                                          describe_errors(*unknown, unknown_result));
    if (unknown_result) {
        check_eq(expr_text(unknown_result->component.root.props.at("role").get()),
                 "{\"kind\":\"literal\",\"value\":\"widget\"}",
                 "an unknown role token reaches the IR untouched");
    }
}

} // namespace lowering_nodes_role_test

int main() {
    lowering_nodes_role_test::test_role_expression_and_literal_forms();
    return lowering_nodes_test::finish("lowering nodes role tests");
}
