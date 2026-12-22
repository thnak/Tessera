// SPDX-License-Identifier: MIT

// ADR-140 section 3.1 and 3.2 (#1797): function values, closures, invocation and component
// references. A closure captures the render-time scope by value (React capture semantics);
// no classes, prototypes, `this` binding or reference cycles exist, so the immutable value is
// reference-counted and safe to copy.

#include "operators.hpp"
#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/ir/component.hpp"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::eval {
namespace {

using detail::fail;

std::unexpected<EvalError> malformed(std::string_view what) {
    return fail("TESSERA_IR_EVAL_MALFORMED", std::string(what));
}

} // namespace

std::expected<Value, EvalError> Evaluator::eval_lambda(const ir::Expr& expr, const Scope& scope,
                                                       std::size_t depth) {
    if (expr.operands.size() != 1 || !expr.operands[0]) {
        return malformed("a lambda needs one body expression");
    }
    if (auto charged = charge_step(); !charged) {
        return std::unexpected(std::move(charged.error()));
    }
    FunctionValue function;
    function.name = expr.id;
    function.params = expr.params;
    function.body = expr.operands[0].get();
    function.captured.reserve(scope.size());
    for (const auto& [name, value] : scope) {
        note_copied(value);
        function.captured.emplace_back(name, value);
    }
    // Deterministic capture order, so an evaluation is reproducible independent of hash order.
    std::sort(function.captured.begin(), function.captured.end(),
              [](const auto& left, const auto& right) { return left.first < right.first; });
    (void)depth;
    return Value::of_function(std::move(function));
}

std::expected<Value, EvalError> Evaluator::apply_function(const FunctionValue& function,
                                                          std::span<const Value> args,
                                                          std::size_t depth) {
    if (function.component != nullptr) {
        return fail("TESSERA_IR_EVAL_TYPE", "a component value cannot be invoked as a function");
    }
    if (function.body == nullptr) {
        return malformed("a function value has no body");
    }
    if (function.params.size() != args.size()) {
        return fail("TESSERA_IR_EVAL_ARITY",
                    "the function takes " + std::to_string(function.params.size()) +
                        " argument(s), got " + std::to_string(args.size()));
    }
    if (auto charged = charge_step(); !charged) {
        return std::unexpected(std::move(charged.error()));
    }
    Scope inner;
    inner.reserve(function.captured.size() + args.size());
    for (const auto& [name, value] : function.captured) {
        note_copied(value);
        inner.insert_or_assign(name, value);
    }
    for (std::size_t i = 0; i < args.size(); ++i) {
        inner.insert_or_assign(function.params[i], args[i]);
    }
    if (!function.name.empty()) {
        // A named function value (a recursive helper or function expression) resolves its own
        // name to itself; the captured values stay immutable, so the copy has no cycle.
        FunctionValue self = function;
        inner.insert_or_assign(function.name, Value::of_function(std::move(self)));
    }
    return eval(*function.body, inner, depth + 1);
}

std::expected<Value, EvalError> Evaluator::eval_invoke(const ir::Expr& expr, const Scope& scope,
                                                       std::size_t depth) {
    if (expr.operands.empty() || !expr.operands[0]) {
        return malformed("a function call needs a callee");
    }
    auto callee = eval(*expr.operands[0], scope, depth + 1);
    if (!callee) {
        return callee;
    }
    const FunctionValue* function = callee->as_function();
    if (function == nullptr) {
        return fail("TESSERA_IR_EVAL_TYPE",
                    "a call target must be a function, got " + std::string(type_name(*callee)));
    }
    std::vector<Value> args;
    args.reserve(expr.operands.size() - 1);
    for (std::size_t i = 1; i < expr.operands.size(); ++i) {
        if (!expr.operands[i]) {
            return malformed("a call argument is missing");
        }
        auto value = eval(*expr.operands[i], scope, depth + 1);
        if (!value) {
            return value;
        }
        args.push_back(std::move(*value));
    }
    return apply_function(*function, args, depth);
}

std::expected<Value, EvalError> Evaluator::eval_component_ref(const ir::Expr& expr) {
    if (expr.id.empty()) {
        return malformed("a component reference needs a component id");
    }
    if (components_ == nullptr) {
        return fail("TESSERA_IR_EVAL_UNKNOWN_REF",
                    "component `" + expr.id + "` cannot be resolved: no module components");
    }
    for (const ir::Component& candidate : *components_) {
        if (candidate.id == expr.id || ("comp::" + candidate.name) == expr.id ||
            candidate.name == expr.id) {
            FunctionValue function;
            function.component = &candidate;
            return Value::of_function(std::move(function));
        }
    }
    return fail("TESSERA_IR_EVAL_UNKNOWN_REF", "component `" + expr.id + "` is not in the module");
}

} // namespace tessera::compiler::eval
