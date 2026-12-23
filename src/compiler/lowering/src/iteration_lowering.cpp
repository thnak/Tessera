// SPDX-License-Identifier: MIT

// The iteration methods of a keyed map and a set (issue #1533): `m.keys()`, `m.values()`,
// `set.values()` and `Array.from(x)`. A set is already a list (ADR-111 item 4), so these are
// either an existing map call or the list itself; no new IR. The declared type decides, and a
// receiver whose type says neither is refused rather than guessed. The parser also writes
// `x.values()` as the source of a rewritten `x.forEach(...)`.

#include "expression_lowering_internal.hpp"

#include <algorithm>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

// The equality `unique_list` applies at run time, for two literals of one kind.
bool same_literal(const ir::LiteralValue& left, const ir::LiteralValue& right) {
    return left.index() == right.index() && std::visit(
                                                [&](const auto& value) {
                                                    using T = std::remove_cvref_t<decltype(value)>;
                                                    if constexpr (std::is_same_v<T, ir::Null>) {
                                                        return true;
                                                    } else {
                                                        return value == std::get<T>(right);
                                                    }
                                                },
                                                left);
}

bool is_map(const std::string& type) {
    return type.starts_with("map<string,");
}

// Whether the lowered value walks as a list: by its declared type, or by being one of the list
// operations, whose element type `static_type` cannot always name.
bool is_list_value(const std::string& type, const ir::Expr& value) {
    if (type.starts_with("list<")) {
        return true;
    }
    switch (value.kind) {
    case ir::ExprKind::ListFilter:
    case ir::ExprKind::ListSlice:
    case ir::ExprKind::ListSort:
    case ir::ExprKind::ListConcat:
    case ir::ExprKind::ListMap:
    case ir::ExprKind::Array:
        return true;
    case ir::ExprKind::Call:
        return value.id == "unique" || value.id == "mapKeys" || value.id == "mapValues";
    default:
        return false;
    }
}

ir::ExprPtr map_view(const char* function, ir::ExprPtr map) {
    std::vector<ir::ExprPtr> args;
    args.push_back(std::move(map));
    return ir::make_call(function, std::move(args));
}

ir::ExprPtr lower_array_from(LoweringState& state, const jsx::Expr& call) {
    constexpr const char* kShape = "`Array.from` copies a set or a list; for a map write "
                                   "`Object.keys(m)` or `Object.values(m)`";
    if (call.operands.size() != 2 || !call.operands[1]) {
        fail(state, "TESSERA_IR_UNSUPPORTED", kShape, call.span);
        return nullptr;
    }
    ir::ExprPtr base = lower_expr(state, *call.operands[1]);
    if (!base) {
        return nullptr;
    }
    if (!is_list_value(static_type(state.context, *base), *base)) {
        fail(state, "TESSERA_IR_UNSUPPORTED", kShape, call.span);
        return nullptr;
    }
    return base;
}

} // namespace

namespace {

// Removes the repeats of a literal array. False, leaving it alone, when an element is not a
// literal.
bool drop_repeated_literals(ir::Expr& array) {
    for (const ir::ExprPtr& element : array.operands) {
        if (!element || element->kind != ir::ExprKind::Literal) {
            return false;
        }
    }
    std::vector<ir::ExprPtr> kept;
    for (ir::ExprPtr& element : array.operands) {
        const bool seen = std::any_of(kept.begin(), kept.end(), [&](const ir::ExprPtr& other) {
            return same_literal(other->literal, element->literal);
        });
        if (!seen) {
            kept.push_back(std::move(element));
        }
    }
    array.operands = std::move(kept);
    return true;
}

} // namespace

ir::ExprPtr lower_new_set(LoweringState& state, const jsx::Expr& call) {
    if (call.operands.size() == 1) {
        return ir::make_array({});
    }
    if (!call.operands[1]) {
        fail(state, "TESSERA_IR_MALFORMED", "a `new Set` argument is missing", call.span);
        return nullptr;
    }
    ir::ExprPtr members = lower_expr(state, *call.operands[1]);
    // A literal array is folded here, so its repeats never reach the state.
    if (!members || (members->kind == ir::ExprKind::Array && drop_repeated_literals(*members))) {
        return members;
    }
    std::vector<ir::ExprPtr> args;
    args.push_back(std::move(members));
    return ir::make_call("unique", std::move(args));
}

std::optional<ir::ExprPtr> lower_iteration_call(LoweringState& state, const jsx::Expr& call,
                                                const jsx::Expr& callee) {
    const jsx::Expr& receiver = *callee.operands[0];
    if (callee.text == "from" && receiver.kind == jsx::ExprKind::Identifier &&
        receiver.text == "Array") {
        return lower_array_from(state, call);
    }
    if ((callee.text != "values" && callee.text != "keys") || call.operands.size() != 1 ||
        (receiver.kind == jsx::ExprKind::Identifier && receiver.text == "Object")) {
        return std::nullopt;
    }
    ir::ExprPtr base = lower_expr(state, receiver);
    if (!base) {
        return ir::ExprPtr();
    }
    const std::string type = static_type(state.context, *base);
    if (is_map(type)) {
        return map_view(callee.text == "keys" ? "mapKeys" : "mapValues", std::move(base));
    }
    if (callee.text == "values" && is_list_value(type, *base)) {
        return base;
    }
    fail(state, "TESSERA_IR_UNSUPPORTED",
         "`." + callee.text +
             "()` walks a map or a set (and `.forEach` a list, map or set); this value is "
             "neither",
         callee.span, "declare the value as `Map<string, T>`, `Set<T>` or `T[]`");
    return ir::ExprPtr();
}

} // namespace tessera::compiler::lowering::internal
