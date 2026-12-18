// SPDX-License-Identifier: MIT

// `focusGroup` accepts an expression prop since #1077 (vertical Tabs forwards its `orientation`
// prop into it), split from lowering_nodes_tests.cpp by size: a conditional, a state reference and
// both literal spellings lower; a literal outside the four axes is rejected.

#include "lowering_nodes_test_util.hpp"

#include <array>
#include <string_view>

namespace lowering_nodes_focus_group_test {

using namespace lowering_nodes_test;

void test_expression_forms_lower() {
    const auto conditional =
        parse(component("  const [vertical, setVertical] = useState<boolean>(false);\n",
                        "<View focusGroup={vertical ? \"vertical\" : \"horizontal\"} "
                        "onClick={() => setVertical(true)} />"));
    const auto conditional_result = lower(*conditional);
    check(conditional_result.has_value(),
          "a conditional focusGroup lowers: " + describe_errors(*conditional, conditional_result));
    if (conditional_result) {
        const ir::Node& root = conditional_result->component.root;
        const auto found = root.props.find("focusGroup");
        check(found != root.props.end() && found->second &&
                  found->second->kind == ir::ExprKind::Conditional,
              "the focusGroup is the conditional expression");
        if (found == root.props.end() || !found->second) {
            return;
        }
        const std::string text = expr_text(found->second.get());
        check(text.find("\"value\":\"vertical\"") != std::string::npos,
              "the vertical axis is one branch");
        check(text.find("\"value\":\"horizontal\"") != std::string::npos,
              "the horizontal axis is the other branch");
    }

    const auto reference =
        parse(component("  const [axis, setAxis] = useState<string>(\"horizontal\");\n",
                        "<View focusGroup={axis} onClick={() => setAxis(\"vertical\")} />"));
    const auto reference_result = lower(*reference);
    check(reference_result.has_value(),
          "a state-reference focusGroup lowers: " + describe_errors(*reference, reference_result));
    if (reference_result) {
        check_eq(expr_text(reference_result->component.root.props.at("focusGroup").get()),
                 "{\"kind\":\"ref\",\"id\":\"state::axis\"}",
                 "the focusGroup expression is the state reference");
    }
}

void test_literal_forms() {
    constexpr std::array<std::string_view, 4> kAxes{"horizontal", "vertical", "both", "grid"};
    for (const std::string_view axis : kAxes) {
        const auto bare = parse(component("", "<View focusGroup=\"" + std::string(axis) + "\" />"));
        const auto bare_result = lower(*bare);
        check(bare_result.has_value(),
              "a literal focusGroup lower: " + describe_errors(*bare, bare_result));
        if (bare_result) {
            check_eq(expr_text(bare_result->component.root.props.at("focusGroup").get()),
                     "{\"kind\":\"literal\",\"value\":\"" + std::string(axis) + "\"}",
                     "the literal axis reaches the IR untouched");
        }
        const auto braces =
            parse(component("", "<View focusGroup={\"" + std::string(axis) + "\"} />"));
        const auto braces_result = lower(*braces);
        check(braces_result.has_value(),
              "a focusGroup literal in braces lowers: " + describe_errors(*braces, braces_result));
    }
}

void test_bad_literals_are_rejected() {
    const auto bare = parse(component("", "<View focusGroup=\"diagonal\" />"));
    const auto bare_result = lower(*bare);
    check(!bare_result.has_value(), "an off-list focusGroup literal is rejected");
    check_eq(first_code(bare_result), "TESSERA_IR_UNSUPPORTED", "the bare literal code");

    const auto braces = parse(component("", "<View focusGroup={\"diagonal\"} />"));
    const auto braces_result = lower(*braces);
    check(!braces_result.has_value(), "an off-list focusGroup literal in braces is rejected");
    check_eq(first_code(braces_result), "TESSERA_IR_UNSUPPORTED", "the braces literal code");

    const auto flag = parse(component("", "<View focusGroup={true} />"));
    const auto flag_result = lower(*flag);
    check(!flag_result.has_value(), "a boolean focusGroup literal is rejected");
    check_eq(first_code(flag_result), "TESSERA_IR_UNSUPPORTED", "the boolean literal code");
}

} // namespace lowering_nodes_focus_group_test

int main() {
    lowering_nodes_focus_group_test::test_expression_forms_lower();
    lowering_nodes_focus_group_test::test_literal_forms();
    lowering_nodes_focus_group_test::test_bad_literals_are_rejected();
    return lowering_nodes_test::finish("lowering nodes focus group tests");
}
