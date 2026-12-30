// SPDX-License-Identifier: MIT

// The operators of a mock script and the conversions they make.

#include "mock/interpreter.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::dev::mock {
namespace {

using jsx::Expr;
using jsx::ExprKind;

bool is_assignment_op(std::string_view op) {
    return op == "=" || op == "+=" || op == "-=" || op == "*=" || op == "/=" || op == "%=" ||
           op == "&&=" || op == "||=" || op == "?\\?=";
}

} // namespace

std::string Interpreter::key_of(const Expr& at, const Value& value) {
    if (const std::string* text = value.string()) {
        return *text;
    }
    if (const double* number = value.number()) {
        return number_text(*number);
    }
    fail(at, "a key is a string or a number");
}

double Interpreter::to_number(const Expr& at, const Value& value) {
    if (const double* number = value.number()) {
        return *number;
    }
    if (const bool* flag = std::get_if<bool>(&value.data)) {
        return *flag ? 1.0 : 0.0;
    }
    if (std::holds_alternative<Null>(value.data)) {
        return 0.0;
    }
    if (value.is_undefined()) {
        return std::nan("");
    }
    fail(at, "expected a number, got a " + std::string(type_of(value)) +
                 "; convert it with `Number(...)`");
}

std::string Interpreter::to_text(const Expr& at, const Value& value) {
    if (const std::string* text = value.string()) {
        return *text;
    }
    if (const double* number = value.number()) {
        return number_text(*number);
    }
    if (const bool* flag = std::get_if<bool>(&value.data)) {
        return *flag ? "true" : "false";
    }
    if (value.is_nullish()) {
        return value.is_undefined() ? "undefined" : "null";
    }
    fail(at, "an object or function has no text; use `JSON.stringify`");
}

Value Interpreter::unary(const Expr& expr, const Env& env) {
    const Expr& operand = *expr.operands[0];
    const std::string_view op = expr.text;
    if (op == "++" || op == "--" || op == "post++" || op == "post--") {
        const double before = to_number(expr, eval(operand, env));
        const double after = before + (op.ends_with("++") ? 1.0 : -1.0);
        (void)assign(operand, Value(after), env);
        return Value(op.starts_with("post") ? before : after);
    }
    if (op == "delete") {
        if (operand.kind != ExprKind::Member) {
            fail(expr, "`delete` removes a member of an object");
        }
        const Value object = eval(*operand.operands[0], env);
        Object* target = object.object();
        if (target == nullptr) {
            fail(expr, "`delete` removes a member of an object");
        }
        (void)target->erase(operand.text == "[]" ? key_of(expr, eval(*operand.operands[1], env))
                                                 : operand.text);
        return Value(true);
    }
    const Value value = eval(operand, env);
    if (op == "!") {
        return Value(!truthy(value));
    }
    if (op == "-") {
        return Value(-to_number(expr, value));
    }
    if (op == "+") {
        return Value(to_number(expr, value));
    }
    if (op == "typeof") {
        return Value(std::string(type_of(value)));
    }
    fail(expr, "`" + expr.text + "` is not supported in a mock");
}

Value Interpreter::arithmetic(const Expr& at, std::string_view op, const Value& left,
                              const Value& right) {
    if (op == "+" && (left.string() != nullptr || right.string() != nullptr)) {
        return text_value(at, to_text(at, left) + to_text(at, right));
    }
    const double a = to_number(at, left);
    const double b = to_number(at, right);
    if (op == "+") {
        return Value(a + b);
    }
    if (op == "-") {
        return Value(a - b);
    }
    if (op == "*") {
        return Value(a * b);
    }
    if (op == "/") {
        return Value(a / b);
    }
    return Value(std::fmod(a, b));
}

Value Interpreter::binary(const Expr& expr, const Env& env) {
    const std::string_view op = expr.text;
    const Expr& lhs = *expr.operands[0];
    const Expr& rhs = *expr.operands[1];
    if (is_assignment_op(op)) {
        if (op == "=") {
            return assign(lhs, eval(rhs, env), env);
        }
        const Value before = eval(lhs, env);
        if (op == "&&=" || op == "||=" || op == "?\?=") {
            const bool write = op == "&&="   ? truthy(before)
                               : op == "||=" ? !truthy(before)
                                             : before.is_nullish();
            return write ? assign(lhs, eval(rhs, env), env) : before;
        }
        return assign(lhs, arithmetic(expr, op.substr(0, 1), before, eval(rhs, env)), env);
    }
    const Value left = eval(lhs, env);
    if (op == "&&") {
        return truthy(left) ? eval(rhs, env) : left;
    }
    if (op == "||") {
        return truthy(left) ? left : eval(rhs, env);
    }
    if (op == "?\?") {
        return left.is_nullish() ? eval(rhs, env) : left;
    }
    const Value right = eval(rhs, env);
    if (op == "===" || op == "!==") {
        return Value(strict_equal(left, right) == (op == "==="));
    }
    if (op == "==" || op == "!=") { // only against null and undefined (the front end's rule)
        const bool equal = (left.is_nullish() && right.is_nullish()) || strict_equal(left, right);
        return Value(equal == (op == "=="));
    }
    if (op == "<" || op == ">" || op == "<=" || op == ">=") {
        const auto ordered = [op](const auto& a, const auto& b) {
            return op == "<" ? a < b : op == ">" ? a > b : op == "<=" ? a <= b : a >= b;
        };
        if (left.string() != nullptr && right.string() != nullptr) {
            return Value(ordered(*left.string(), *right.string()));
        }
        return Value(ordered(to_number(expr, left), to_number(expr, right)));
    }
    if (op == "+" || op == "-" || op == "*" || op == "/" || op == "%") {
        return arithmetic(expr, op, left, right);
    }
    fail(expr, "`" + expr.text + "` is not supported in a mock");
}

Value Interpreter::assign(const Expr& target, const Value& value, const Env& env) {
    if (target.kind == ExprKind::Identifier) {
        for (Scope* scope = env.get(); scope != nullptr; scope = scope->parent.get()) {
            if (const auto found = scope->names.find(target.text); found != scope->names.end()) {
                if (!found->second.assignable) {
                    fail(target, "`" + target.text + "` is a constant; declare it with `let`");
                }
                found->second.value = value;
                return value;
            }
        }
        fail(target, "`" + target.text + "` is not defined");
    }
    if (target.kind != ExprKind::Member) {
        fail(target, "this cannot be assigned to");
    }
    const Value object = eval(*target.operands[0], env);
    const std::string name =
        target.text == "[]" ? key_of(target, eval(*target.operands[1], env)) : target.text;
    if (Object* members = object.object()) {
        if (members->members.size() >= kMaxItems && members->find(name) == nullptr) {
            fail(target, "an object has more than 100000 members");
        }
        members->set(name, value);
        return value;
    }
    if (Array* array = object.array()) {
        std::size_t index = 0;
        const bool digits = !name.empty() && name.size() <= 6 &&
                            std::ranges::all_of(name, [](char c) { return c >= '0' && c <= '9'; });
        if (!digits) {
            fail(target, "an array is assigned by index");
        }
        for (const char c : name) {
            index = index * 10 + static_cast<std::size_t>(c - '0');
        }
        if (index >= kMaxItems) {
            fail(target, "an array is longer than 100000");
        }
        if (index >= array->items.size()) {
            array->items.resize(index + 1);
        }
        array->items[index] = value;
        return value;
    }
    fail(target, "cannot set `" + name + "` of " + std::string(type_of(object)));
}

} // namespace tessera::dev::mock
