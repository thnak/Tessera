// SPDX-License-Identifier: MIT

#include "mock/interpreter.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace tessera::dev::mock {
namespace {

using jsx::Expr;
using jsx::ExprKind;

constexpr std::array<std::string_view, 16> kGlobals = {
    "Math",       "JSON", "Object",   "Array",     "Number",   "String", "Boolean",    "Error",
    "defineMock", "NaN",  "Infinity", "undefined", "parseInt", "isNaN",  "parseFloat", "isFinite"};

bool has_optional_link(const Expr& expr) {
    return expr.kind == ExprKind::OptionalMember ||
           ((expr.kind == ExprKind::Member || expr.kind == ExprKind::Call) &&
            !expr.operands.empty() && has_optional_link(*expr.operands[0]));
}

} // namespace

bool is_mock_global(std::string_view name) noexcept {
    return std::ranges::find(kGlobals, name) != kGlobals.end();
}

double Random::next() {
    state += 0x6d2b79f5U;
    std::uint32_t t = state;
    t = (t ^ (t >> 15U)) * (t | 1U);
    t ^= t + (t ^ (t >> 7U)) * (t | 61U);
    return static_cast<double>(t ^ (t >> 14U)) / 4294967296.0;
}

Interpreter::Interpreter()
    : globals_(std::make_shared<Scope>()) {
    for (const std::string_view name : kGlobals) {
        const std::string text(name);
        globals_->names[text] = {Value(Builtin{text}), false};
    }
    globals_->names["NaN"].value = Value(std::nan(""));
    globals_->names["Infinity"].value = Value(HUGE_VAL);
    globals_->names["undefined"].value = Value();
    module_ = std::make_shared<Scope>();
    module_->parent = globals_;
}

Interpreter::~Interpreter() {
    end();
    module_->names.clear();
}

void Interpreter::begin(std::size_t budget) {
    budget_ = budget;
    steps_ = 0;
    depth_ = 0;
}

void Interpreter::fail(const Expr& at, std::string message) const {
    throw Failure{"TESSERA_MOCK_HANDLER_ERROR", std::move(message), at.span.offset};
}

void Interpreter::charge(const Expr& at, std::size_t steps) {
    steps_ += steps;
    if (steps_ > budget_) {
        throw Failure{"TESSERA_MOCK_TIMEOUT",
                      "the mock ran over its step budget (an endless loop?)", at.span.offset};
    }
}

Interpreter::Env Interpreter::child(const Env& parent) {
    auto scope = std::make_shared<Scope>();
    scope->parent = parent;
    if (!loading_) {
        locals_.push_back(scope);
    }
    return scope;
}

Value Interpreter::text_value(const Expr& at, std::string text) {
    if (text.size() > kMaxText) {
        fail(at, "a string is longer than 1 MiB");
    }
    charge(at, text.size() / 64);
    return Value(std::move(text));
}

Value Interpreter::run_module(const jsx::ScriptModule& module) {
    loading_ = true;
    for (const jsx::ExprPtr& item : module.statements) {
        (void)statement(*item, module_);
    }
    Value exported = module.exported ? eval(*module.exported, module_) : Value();
    loading_ = false;
    return exported;
}

namespace {

bool holds_call_function(const Value& value, std::size_t depth) {
    if (depth > 32) {
        return false;
    }
    if (const Function* function = value.function()) {
        return function->from_call;
    }
    if (const Array* array = value.array()) {
        return std::ranges::any_of(array->items, [depth](const Value& item) {
            return holds_call_function(item, depth + 1);
        });
    }
    if (const Object* object = value.object()) {
        return std::ranges::any_of(object->members, [depth](const auto& member) {
            return holds_call_function(member.second, depth + 1);
        });
    }
    return false;
}

} // namespace

void Interpreter::end() {
    bool kept = false;
    for (const auto& [name, binding] : module_->names) {
        kept = kept || holds_call_function(binding.value, 0);
    }
    if (kept) {
        for (auto& [name, binding] : module_->names) {
            if (holds_call_function(binding.value, 0)) {
                binding.value = Value();
            }
        }
    }
    for (const std::weak_ptr<Scope>& local : locals_) {
        if (const auto scope = local.lock()) {
            scope->names.clear();
        }
    }
    locals_.clear();
    if (kept) {
        throw Failure{"TESSERA_MOCK_HANDLER_ERROR",
                      "a mock cannot keep a function between calls; keep data in `ctx.session`", 0};
    }
}

Value Interpreter::call(const Value& function, std::span<const Value> args) {
    static const Expr kEntry;
    return invoke(kEntry, function, args);
}

Value Interpreter::bind_path(const Expr& at, Value value,
                             const std::vector<jsx::PatternStep>& path) {
    for (const jsx::PatternStep& step : path) {
        if (value.is_nullish()) {
            fail(at, "cannot destructure null or undefined");
        }
        value = step.is_index ? member(at, value, number_text(static_cast<double>(step.index)))
                              : member(at, value, step.field);
    }
    return value;
}

Value Interpreter::invoke(const Expr& at, const Value& function, std::span<const Value> args) {
    charge(at);
    if (const auto* native = std::get_if<Builtin>(&function.data)) {
        return builtin(at, native->name, args);
    }
    const Function* target = function.function();
    if (target == nullptr) {
        fail(at, "the value called is not a function");
    }
    if (++depth_ > kMaxCallDepth) {
        fail(at, "calls nest deeper than 64");
    }
    const Expr& arrow = *target->arrow;
    const Env env = child(target->captured);
    if (!arrow.text.empty()) { // a named function may call itself
        env->names[arrow.text] = {function, false};
    }
    const auto argument = [args](std::size_t index) {
        return index < args.size() ? args[index] : Value();
    };
    if (arrow.param_bindings.empty()) {
        for (std::size_t i = 0; i < arrow.params.size(); ++i) {
            env->names[arrow.params[i]] = {argument(i), true};
        }
    } else {
        for (const jsx::ParamPatternBinding& binding : arrow.param_bindings) {
            env->names[binding.local] = {bind_path(arrow, argument(binding.param), binding.path),
                                         true};
        }
    }
    Value result;
    if (arrow.arrow_block_body) {
        Completion done = block(arrow.operands, env);
        if (done.flow == Flow::Return) {
            result = std::move(done.value);
        }
    } else if (!arrow.operands.empty()) {
        result = eval(*arrow.operands[0], env);
    }
    --depth_;
    return result;
}

Value Interpreter::identifier(const Expr& expr, const Env& env) {
    for (const Scope* scope = env.get(); scope != nullptr; scope = scope->parent.get()) {
        if (const auto found = scope->names.find(expr.text); found != scope->names.end()) {
            return found->second.value;
        }
    }
    fail(expr, "`" + expr.text + "` is not defined");
}

Value Interpreter::object_literal(const Expr& expr, const Env& env) {
    auto out = make_object();
    const auto spread = [&](const Expr& part) {
        const Value value = eval(part, env);
        if (const Object* object = value.object()) {
            charge(part, object->members.size());
            for (const auto& [key, member] : object->members) {
                out->set(key, member);
            }
        } else if (!value.is_nullish()) {
            fail(part, "`...` spreads an object here");
        }
    };
    std::size_t next = 0;
    for (std::size_t i = 0; i <= expr.properties.size(); ++i) {
        if (expr.spread_base && expr.spread_base_position == i) {
            spread(*expr.spread_base);
        }
        while (next < expr.spread_positions.size() && expr.spread_positions[next] == i) {
            spread(*expr.spread_parts[next++]);
        }
        if (i == expr.properties.size()) {
            break;
        }
        const bool computed = i < expr.computed_keys.size() && expr.computed_keys[i];
        const std::string key =
            computed ? key_of(expr, eval(*expr.computed_keys[i], env)) : expr.properties[i].key;
        out->set(key, eval(*expr.properties[i].value, env));
    }
    return Value(std::move(out));
}

Value Interpreter::eval(const Expr& expr, const Env& env) {
    charge(expr);
    switch (expr.kind) {
    case ExprKind::Number:
        return Value(expr.number);
    case ExprKind::String:
        return text_value(expr, expr.text);
    case ExprKind::Boolean:
        return Value(expr.boolean);
    case ExprKind::Null:
        return Value(Null{});
    case ExprKind::Identifier:
        return identifier(expr, env);
    case ExprKind::Template: {
        std::string out;
        for (std::size_t i = 0; i < expr.template_strings.size(); ++i) {
            out += expr.template_strings[i];
            if (i < expr.operands.size()) {
                out += to_text(expr, eval(*expr.operands[i], env));
            }
            if (out.size() > kMaxText) {
                fail(expr, "a string is longer than 1 MiB");
            }
        }
        return text_value(expr, std::move(out));
    }
    case ExprKind::Unary:
        return unary(expr, env);
    case ExprKind::Binary:
        return binary(expr, env);
    case ExprKind::Conditional:
        return eval(*expr.operands[truthy(eval(*expr.operands[0], env)) ? 1 : 2], env);
    case ExprKind::Member:
    case ExprKind::OptionalMember: {
        const Value object = eval(*expr.operands[0], env);
        if (object.is_nullish() && has_optional_link(expr)) {
            return {};
        }
        const std::string name =
            expr.text == "[]" ? key_of(expr, eval(*expr.operands[1], env)) : expr.text;
        return member(expr, object, name);
    }
    case ExprKind::Array: {
        auto out = make_array();
        for (const jsx::ExprPtr& operand : expr.operands) {
            if (operand->kind == ExprKind::Spread) {
                const Value part = eval(*operand->operands[0], env);
                const Array* array = part.array();
                if (array == nullptr) {
                    fail(*operand, "`...` spreads an array here");
                }
                charge(*operand, array->items.size());
                out->items.insert(out->items.end(), array->items.begin(), array->items.end());
            } else {
                out->items.push_back(eval(*operand, env));
            }
            if (out->items.size() > kMaxItems) {
                fail(expr, "an array is longer than 100000");
            }
        }
        return Value(std::move(out));
    }
    case ExprKind::Object:
        return object_literal(expr, env);
    case ExprKind::Arrow: {
        auto function = std::make_shared<Function>();
        function->arrow = &expr;
        function->captured = env;
        function->from_call = !loading_;
        return Value(std::move(function));
    }
    case ExprKind::Call: {
        const Expr& callee = *expr.operands[0];
        Value target;
        Value object;
        std::string name;
        const bool on_member =
            callee.kind == ExprKind::Member || callee.kind == ExprKind::OptionalMember;
        if (on_member) {
            object = eval(*callee.operands[0], env);
            if (object.is_nullish() && has_optional_link(callee)) {
                return {};
            }
            name =
                callee.text == "[]" ? key_of(callee, eval(*callee.operands[1], env)) : callee.text;
        } else {
            target = eval(callee, env);
        }
        std::vector<Value> args;
        for (std::size_t i = 1; i < expr.operands.size(); ++i) {
            const Expr& operand = *expr.operands[i];
            if (operand.kind == ExprKind::Spread) {
                const Value part = eval(*operand.operands[0], env);
                const Array* array = part.array();
                if (array == nullptr) {
                    fail(operand, "`...` spreads an array here");
                }
                charge(operand, array->items.size());
                args.insert(args.end(), array->items.begin(), array->items.end());
            } else {
                args.push_back(eval(operand, env));
            }
        }
        if (expr.boolean) {
            fail(expr, "`new` is not supported in a mock; use an array or an object");
        }
        return on_member ? method(expr, object, name, args) : invoke(expr, target, args);
    }
    default:
        fail(expr, "this expression is not supported in a mock");
    }
}

} // namespace tessera::dev::mock
