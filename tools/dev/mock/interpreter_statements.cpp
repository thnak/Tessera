// SPDX-License-Identifier: MIT

// The statements of a mock script.

#include "mock/interpreter.hpp"

#include <vector>

namespace tessera::dev::mock {
namespace {

using jsx::Expr;
using jsx::ExprKind;

} // namespace

Interpreter::Completion Interpreter::block(std::span<const jsx::ExprPtr> statements,
                                           const Env& env) {
    for (const jsx::ExprPtr& item : statements) {
        Completion done = statement(*item, env);
        if (done.flow != Flow::Next) {
            return done;
        }
    }
    return {};
}

Interpreter::Completion Interpreter::statement(const Expr& expr, const Env& env) {
    charge(expr);
    switch (expr.kind) {
    case ExprKind::Return: {
        Value value = expr.operands.empty() ? Value() : eval(*expr.operands[0], env);
        if (expr.text != "throw") {
            return {Flow::Return, std::move(value)};
        }
        const Object* error = value.object();
        const Value* message =
            error != nullptr ? const_cast<Object*>(error)->find("message") : nullptr;
        fail(expr, "the mock threw: " + to_text(expr, message != nullptr ? *message : value));
    }
    case ExprKind::Const: {
        Value value = expr.operands.empty() ? Value() : eval(*expr.operands[0], env);
        if (env->names.contains(expr.text)) {
            fail(expr, "`" + expr.text + "` is declared twice");
        }
        env->names[expr.text] = {std::move(value), expr.boolean};
        return {};
    }
    case ExprKind::If: {
        if (truthy(eval(*expr.operands[0], env))) {
            return statement(*expr.operands[1], env);
        }
        return expr.operands.size() > 2 ? statement(*expr.operands[2], env) : Completion{};
    }
    case ExprKind::Block:
        return block(expr.operands, child(env));
    case ExprKind::ForOf:
        return for_of(expr, env);
    case ExprKind::Loop:
        return loop(expr, env);
    case ExprKind::Try:
        return try_statement(expr, env);
    case ExprKind::BreakContinue:
        return {expr.text == "break" ? Flow::Break : Flow::Continue, {}};
    default:
        (void)eval(expr, env);
        return {};
    }
}

Interpreter::Completion Interpreter::for_of(const Expr& expr, const Env& env) {
    const Value source = eval(*expr.operands[0], env);
    std::vector<Value> items;
    if (const Array* array = source.array()) {
        items = array->items;
    } else {
        fail(expr, "`for...of` walks an array");
    }
    for (Value& item : items) {
        charge(expr);
        const Env scope = child(env);
        scope->names[expr.text] = {std::move(item), false};
        Completion done = statement(*expr.operands[1], scope);
        if (done.flow == Flow::Return) {
            return done;
        }
        if (done.flow == Flow::Break) {
            break;
        }
    }
    return {};
}

Interpreter::Completion Interpreter::loop(const Expr& expr, const Env& env) {
    const Env scope = child(env);
    for (const jsx::ExprPtr& init : expr.operands[0]->operands) {
        (void)statement(*init, scope);
    }
    while (truthy(eval(*expr.operands[1], scope))) {
        charge(expr);
        Completion done = statement(*expr.operands[3], scope);
        if (done.flow == Flow::Return) {
            return done;
        }
        if (done.flow == Flow::Break) {
            break;
        }
        for (const jsx::ExprPtr& update : expr.operands[2]->operands) {
            (void)eval(*update, scope);
        }
    }
    return {};
}

Interpreter::Completion Interpreter::try_statement(const Expr& expr, const Env& env) {
    Completion done;
    try {
        done = statement(*expr.operands[0], env);
    } catch (const Failure& failure) {
        // A spent budget is not the script's to catch.
        if (failure.code != "TESSERA_MOCK_HANDLER_ERROR" || !expr.boolean) {
            (void)statement(*expr.operands[2], env);
            throw;
        }
        const Env scope = child(env);
        if (!expr.text.empty()) {
            auto error = make_object();
            error->set("message", Value(failure.message));
            scope->names[expr.text] = {Value(std::move(error)), false};
        }
        done = statement(*expr.operands[1], scope);
    }
    Completion last = statement(*expr.operands[2], env);
    return last.flow != Flow::Next ? last : done;
}

} // namespace tessera::dev::mock
