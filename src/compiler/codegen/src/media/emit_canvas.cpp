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
    // A named surface is an image with a name; an unnamed one is decorative, dropped from the
    // accessibility tree by role="presentation" - the Image.alt="" / Path-without-label rule.
    // An explicit role replaces both arms (the a11y tree gives it precedence), and an explicit
    // aria-label already names the node, so neither is overwritten here.
    const bool explicit_named =
        prop_of(node, "aria-label") != nullptr || prop_of(node, "aria-labelledby") != nullptr;
    const ir::Expr* label = prop_of(node, "label");
    if (label == nullptr) {
        if (!explicit_named && prop_of(node, "role") == nullptr) {
            writer.line(std::string(variable) + "->set_role(tessera::ui::AriaRole::Presentation);");
        }
        return true;
    }
    if (explicit_named) {
        return true; // an explicit name already wins the precedence
    }
    const std::optional<std::string_view> text = literal_text_of(label);
    if (!text) {
        return fail(error, "`Canvas` node `" + node.id +
                               "` has a non-literal `label`; only a string literal is supported "
                               "as the accessible name");
    }
    if (text->empty()) {
        if (prop_of(node, "role") == nullptr) {
            writer.line(std::string(variable) + "->set_role(tessera::ui::AriaRole::Presentation);");
        }
        return true;
    }
    writer.line(std::string(variable) + "->set_aria(tessera::ui::AriaKey::Label, " +
                literal_text(ir::LiteralValue{std::string(*text)}) + ");");
    return true;
}

} // namespace tessera::compiler::codegen::internal
