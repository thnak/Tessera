// SPDX-License-Identifier: MIT

// `Canvas.label` -> `aria-label` (P18, elements-other.md section 1.1): the same rule as
// `Path.label`, kept in its own small file so emit_node_attributes.cpp stays under the size
// limit and the Canvas rule can grow with mode (b) without touching the vector payload code.

#include "emit_canvas.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace tessera::compiler::codegen::internal {
namespace {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

const ir::Expr* prop_of(const ir::Node& node, std::string_view name) {
    const auto found = node.props.find(std::string(name));
    return found == node.props.end() ? nullptr : found->second.get();
}

std::optional<std::string_view> literal_text_of(const ir::Expr* expr) {
    if (expr == nullptr || expr->kind != ir::ExprKind::Literal) {
        return std::nullopt;
    }
    if (const auto* text = std::get_if<std::string>(&expr->literal)) {
        return *text;
    }
    return std::nullopt;
}

} // namespace

bool emit_canvas_label(CppWriter& writer, const ir::Node& node, std::string_view variable,
                       std::string& error) {
    const ir::Expr* label = prop_of(node, "label");
    if (label == nullptr) {
        return true; // decorative, like a Path without a label
    }
    if (prop_of(node, "aria-label") != nullptr) {
        return true; // an explicit aria-label already wins the name precedence
    }
    const std::optional<std::string_view> text = literal_text_of(label);
    if (!text) {
        return fail(error, "`Canvas` node `" + node.id +
                               "` has a non-literal `label`; only a string literal is supported "
                               "as the accessible name");
    }
    if (!text->empty()) {
        writer.line(std::string(variable) + "->set_aria(\"aria-label\", " +
                    literal_text(ir::LiteralValue{std::string(*text)}) + ");");
    }
    return true;
}

} // namespace tessera::compiler::codegen::internal
