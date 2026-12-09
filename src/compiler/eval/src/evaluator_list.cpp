// SPDX-License-Identifier: MIT

// List concatenation and the handler loop (ADR-111 items 1 and 3), split from evaluator.cpp, which
// is at the 500-line hard limit.

#include "tessera/compiler/eval/evaluator.hpp"

#include <string>
#include <utility>

namespace tessera::compiler::eval {
namespace {
std::unexpected<EvalError> bad(std::string code, std::string message) {
    return std::unexpected(EvalError{std::move(code), std::move(message)});
}
} // namespace

std::expected<Value, EvalError> Evaluator::eval_list_concat(const ir::Expr& expr,
                                                            const Scope& scope, std::size_t depth) {
    List joined;
    for (const ir::ExprPtr& part : expr.operands) {
        if (!part) {
            return bad("TESSERA_IR_EVAL_MALFORMED", "a list concat part is missing");
        }
        auto value = eval(*part, scope, depth + 1);
        if (!value) {
            return value;
        }
        const List* items = value->as_list();
        if (items == nullptr) {
            return bad("TESSERA_IR_EVAL_TYPE",
                       "a spread needs a list, got " + std::string(type_name(*value)));
        }
        joined.insert(joined.end(), items->begin(), items->end());
    }
    return Value::of_list(std::move(joined));
}

std::expected<void, EvalError> Evaluator::run_for_each(const ir::Action& action, Scope& scope) {
    if (!action.value || action.item.empty()) {
        return bad("TESSERA_IR_EVAL_MALFORMED", "a `forEach` action needs a source and an item");
    }
    auto source = eval(*action.value, scope, 0);
    if (!source) {
        return std::unexpected(std::move(source.error()));
    }
    const List* items = source->as_list();
    if (items == nullptr) {
        return bad("TESSERA_IR_EVAL_TYPE",
                   "a loop needs a list, got " + std::string(type_name(*source)));
    }
    // The source is snapshotted before the body runs, as the generated loop copies a derived list
    // and a body that writes the list's own cell must not change what the loop walks.
    const List snapshot = *items;
    const auto outer = scope.find(action.item);
    std::optional<Value> shadowed;
    if (outer != scope.end()) {
        shadowed = outer->second;
    }
    std::expected<void, EvalError> result;
    for (const Value& item : snapshot) {
        if (auto charged = charge_step(); !charged) {
            result = std::move(charged);
            break;
        }
        scope[action.item] = item;
        result = run(action.then_actions, scope);
        if (!result) {
            break;
        }
    }
    if (shadowed) {
        scope[action.item] = *shadowed;
    } else {
        scope.erase(action.item);
    }
    return result;
}

} // namespace tessera::compiler::eval
