// SPDX-License-Identifier: MIT

#include "emit_field_array_action.hpp"
#include "emit_payload_locals.hpp"
#include "expr/emit_expr.hpp"

#include <cstddef>
#include <variant>
#include <vector>

namespace tessera::compiler::codegen::internal {

std::string field_array_member(std::string_view name) {
    std::string out = "tsr_array_";
    for (const char c : name) {
        const bool word =
            (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        out += word ? c : '_';
    }
    return out + "_";
}

std::string field_array_row_submit(std::string_view name) {
    return field_array_member(name) + "row_submit";
}

void emit_field_array_row_wiring(CppWriter& writer, const ir::Component& row,
                                 const std::string& instance) {
    if (row.root.kind != ir::NodeKind::Component || row.root.component != "comp::FieldArrayRow") {
        return;
    }
    const auto name = row.root.props.find("name");
    const std::string* text =
        name != row.root.props.end() ? std::get_if<std::string>(&name->second->literal) : nullptr;
    if (text == nullptr) {
        return; // the row component's own form binding refuses it
    }
    writer.line(instance + "->tsr_lend(this->" + field_array_member(*text) + ", &" +
                field_array_row_submit(*text) + ", this);");
}

bool emit_field_array_action(const ir::Action& action, const ir::Component& component,
                             std::span<const ir::Param> params, std::string& body,
                             std::string& error) {
    constexpr std::string_view kTarget = "array::";
    const bool append = action.method == "append";
    const bool remove = action.method == "remove";
    const std::size_t first = append ? 0 : 1; // the value arguments follow the index
    if (!action.target.starts_with(kTarget) || action.args.size() < first) {
        error = "a field array action is malformed";
        return false;
    }
    std::vector<std::string> args;
    for (const ir::ExprPtr& arg : action.args) {
        const ExprEmission value = emit_expr(*arg, component, payload_field_locals(params));
        if (!value.error.empty()) {
            error = value.error;
            return false;
        }
        args.push_back(value.text);
    }
    const std::string member =
        field_array_member(std::string_view(action.target).substr(kTarget.size()));
    std::string call = member + "->" + action.method + "(";
    if (!append) {
        call += "static_cast<std::size_t>(" + args[0] + ")";
    }
    if (!remove && args.size() > first) {
        call += append ? "" : ", ";
        call += "std::array<tessera::ui::forms::FormValue, " + std::to_string(args.size() - first) +
                ">{";
        for (std::size_t i = first; i < args.size(); ++i) {
            call += i == first ? "" : ", ";
            call += "tessera::ui::forms::FormValue::from_string(" + args[i] + ")";
        }
        call += "}";
    }
    body += "if (" + member + " != nullptr) {\n(void)" + call + ");\n}\n";
    return true;
}

} // namespace tessera::compiler::codegen::internal
