// SPDX-License-Identifier: MIT

// Runtime application of a dynamic `focusGroup` expression (docs/specs/jsx-intrinsics-v1/
// common-and-events.md section 4): the generated apply_state() maps the current string to the
// scene node's FocusGroup enum, with an unknown value acting as "both".

#include "emit_focus_group.hpp"

#include <string>
#include <string_view>

namespace tessera::compiler::codegen::internal {

void emit_focus_group_apply(CppWriter& writer, std::string_view node_expr,
                            std::string_view value_expr) {
    const std::string node(node_expr);
    const std::string value(value_expr);
    writer.line("const std::string_view tessera_focus_group_value(" + value + ");");
    writer.line("if (tessera_focus_group_value == \"horizontal\") {");
    ++writer.indent;
    writer.line(node + "->set_focus_group(tessera::ui::Node::FocusGroup::Horizontal);");
    --writer.indent;
    writer.line("} else if (tessera_focus_group_value == \"vertical\") {");
    ++writer.indent;
    writer.line(node + "->set_focus_group(tessera::ui::Node::FocusGroup::Vertical);");
    --writer.indent;
    writer.line("} else if (tessera_focus_group_value == \"grid\") {");
    ++writer.indent;
    writer.line(node + "->set_focus_group(tessera::ui::Node::FocusGroup::Grid);");
    --writer.indent;
    writer.line("} else {");
    ++writer.indent;
    writer.line(node + "->set_focus_group(tessera::ui::Node::FocusGroup::Both);");
    --writer.indent;
    writer.line("}");
}

} // namespace tessera::compiler::codegen::internal
