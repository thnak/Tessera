// SPDX-License-Identifier: MIT

#include "tessera/compiler/ir/component.hpp"
#include "tessera/compiler/ir/expr.hpp"

#include <algorithm>
#include <cstddef>
#include <type_traits>
#include <variant>

namespace tessera::compiler::ir {
namespace {

bool same_literal(const LiteralValue& left, const LiteralValue& right) {
    return left.index() == right.index() && std::visit(
                                                [&](const auto& value) {
                                                    using Value = std::decay_t<decltype(value)>;
                                                    if constexpr (std::is_same_v<Value, Null>) {
                                                        return true;
                                                    } else {
                                                        return value == std::get<Value>(right);
                                                    }
                                                },
                                                left);
}

// Structural equality over the expression forms a condition is built from. Every other form
// compares unequal, which only means two roots are not proven exclusive.
bool same(const Expr& left, const Expr& right) {
    const bool comparable = left.kind == ExprKind::Ref || left.kind == ExprKind::Literal ||
                            left.kind == ExprKind::Unary || left.kind == ExprKind::Binary ||
                            left.kind == ExprKind::Call;
    return comparable && left.kind == right.kind && left.id == right.id && left.op == right.op &&
           same_literal(left.literal, right.literal) &&
           std::ranges::equal(
               left.operands, right.operands,
               [](const ExprPtr& a, const ExprPtr& b) { return a && b && same(*a, *b); });
}

bool negates(const Expr& left, const Expr& right) {
    return left.kind == ExprKind::Unary && left.op == "!" && left.operands.size() == 1 &&
           left.operands[0] && same(*left.operands[0], right);
}

// Calls `found` on the condition and on every operand of its `&&` chain until one answers true.
template<typename Found> bool any_conjunct(const Expr& condition, const Found& found) {
    if (found(condition)) {
        return true;
    }
    return condition.kind == ExprKind::Binary && condition.op == "&&" &&
           std::ranges::any_of(condition.operands, [&](const ExprPtr& side) {
               return side && any_conjunct(*side, found);
           });
}

bool exclusive(const Expr& left, const Expr& right) {
    return any_conjunct(left, [&](const Expr& a) {
        return any_conjunct(right, [&](const Expr& b) { return negates(a, b) || negates(b, a); });
    });
}

} // namespace

bool shows_at_most_one_root(const Component& component) {
    const auto& roots = component.root.children;
    if (component.root.kind != NodeKind::Fragment || roots.empty() ||
        !std::ranges::all_of(
            roots, [](const Node& root) { return root.condition != nullptr && !root.loop; })) {
        return false;
    }
    for (std::size_t i = 0; i < roots.size(); ++i) {
        for (std::size_t j = i + 1; j < roots.size(); ++j) {
            if (!exclusive(*roots[i].condition, *roots[j].condition)) {
                return false;
            }
        }
    }
    return true;
}

} // namespace tessera::compiler::ir
