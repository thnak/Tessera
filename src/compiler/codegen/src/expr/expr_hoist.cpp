// SPDX-License-Identifier: MIT

// See expr_hoist.hpp.

#include "expr_hoist.hpp"

#include <bit>
#include <string_view>
#include <utility>
#include <variant>

namespace tessera::compiler::codegen::internal {
namespace {

thread_local ExprHoister* g_active = nullptr;

void append_literal(std::string& key, const ir::LiteralValue& literal) {
    key += static_cast<char>('0' + literal.index());
    if (const auto* text = std::get_if<std::string>(&literal)) {
        key += std::to_string(text->size());
        key += ':';
        key += *text;
    } else if (const auto* integer = std::get_if<std::int64_t>(&literal)) {
        key += std::to_string(*integer);
    } else if (const auto* real = std::get_if<double>(&literal)) {
        key += std::to_string(std::bit_cast<std::uint64_t>(*real));
    } else if (const auto* flag = std::get_if<bool>(&literal)) {
        key += *flag ? '1' : '0';
    }
}

void append_text(std::string& key, std::string_view text) {
    key += std::to_string(text.size());
    key += ':';
    key += text;
}

} // namespace

ExprHoistScope::ExprHoistScope(ExprHoister& hoister)
    : previous_(g_active) {
    g_active = &hoister;
}

ExprHoistScope::~ExprHoistScope() {
    g_active = previous_;
}

ExprHoister* active_hoister() {
    return g_active;
}

// Hash-conses the tree: two subtrees get the same id exactly when they are structurally equal, so
// the id of a node is built from its children's ids and the cost is one string per node. Only the
// pure kinds the emitter spells without context are keyable; anything else (a template, a list
// operation, a record, an element) makes every ancestor unkeyable and therefore inline.
ExprHoister::Info ExprHoister::analyze(const ir::Expr& expr) {
    std::string key;
    std::size_t nodes = 1;
    key += static_cast<char>('a' + static_cast<int>(expr.kind));
    switch (expr.kind) {
    case ir::ExprKind::Literal:
        append_literal(key, expr.literal);
        break;
    case ir::ExprKind::Ref:
        append_text(key, expr.id);
        break;
    case ir::ExprKind::Binary:
    case ir::ExprKind::Unary:
    case ir::ExprKind::Conditional:
    case ir::ExprKind::Call: {
        append_text(key, expr.op);
        append_text(key, expr.id);
        for (const ir::ExprPtr& operand : expr.operands) {
            if (!operand) {
                return {};
            }
            const Info child = analyze(*operand);
            if (child.id == 0) {
                return {};
            }
            nodes += child.nodes;
            key += '#';
            key += std::to_string(child.id);
        }
        break;
    }
    default:
        return {};
    }
    const auto [it, inserted] = interned_.try_emplace(std::move(key), interned_.size() + 1);
    return Info{it->second, nodes};
}

std::optional<ExprEmission>
ExprHoister::hoist(const ir::Expr& expr, const std::function<ExprEmission()>& emit,
                   const std::function<std::optional<TextValueType>()>& type_of) {
    if (expr.kind == ir::ExprKind::Literal || expr.kind == ir::ExprKind::Ref) {
        return std::nullopt;
    }
    const Info info = analyze(expr);
    if (info.id == 0 || info.nodes < kHoistMinNodes) {
        return std::nullopt;
    }
    if (const auto found = function_of_.find(info.id); found != function_of_.end()) {
        return ExprEmission{functions_[found->second].name + "()", {}};
    }
    const std::optional<TextValueType> type = type_of();
    if (!type.has_value()) {
        return std::nullopt;
    }
    ExprEmission body = emit();
    if (!body.error.empty()) {
        return body;
    }
    // The ordinal is taken after the operands were emitted, so an inner function is declared
    // before the function that calls it.
    std::string name = "tessera_expr_" + std::to_string(functions_.size() + 1);
    function_of_.emplace(info.id, functions_.size());
    // A conditional returns by value even for strings. Its result type can be a view of a
    // temporary materialized from one branch (a std::string operand against a string_view one),
    // and `decltype(auto)` would hand the caller a view of a destroyed temporary. `auto` alone is
    // not enough: the conversion to the view already happens inside the ternary. Materializing
    // into a std::string is safe because the temporary still lives until the end of that
    // initializer's full expression, and the hoist threshold keeps this to large expressions
    // (small conditionals stay inline, where the view cannot outlive its temporary).
    const bool conditional_string =
        *type == TextValueType::String && expr.kind == ir::ExprKind::Conditional;
    const bool by_value = *type != TextValueType::String || conditional_string;
    functions_.push_back(Function{name, std::move(body.text), by_value, conditional_string});
    return ExprEmission{std::move(name) + "()", {}};
}

void ExprHoister::write_definitions(CppWriter& writer, const std::string& class_name) const {
    for (const Function& function : functions_) {
        writer.line("// A pure subexpression shared by every use (see expr_hoist.hpp).");
        writer.open("auto " + class_name + "::" + function.name + "() const" +
                    (function.by_value ? "" : " -> decltype(auto)"));
        if (function.materialize_string) {
            writer.line("std::string tessera_value(" + function.body + ");");
            writer.line("return tessera_value;");
        } else {
            writer.line("return (" + function.body + ");");
        }
        writer.close("");
        writer.line("");
    }
}

std::vector<std::string> ExprHoister::declarations() const {
    std::vector<std::string> lines;
    lines.emplace_back(
        "// Pure subexpressions emitted once and called from every use (expr_hoist.hpp).");
    for (const Function& function : functions_) {
        lines.push_back("auto " + function.name + "() const" +
                        (function.by_value ? ";" : " -> decltype(auto);"));
    }
    return lines;
}

} // namespace tessera::compiler::codegen::internal
