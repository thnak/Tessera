// SPDX-License-Identifier: MIT

// `map<string,V>` operations (ADR-111 item 4) as C++ over `string_map.hpp`: `mapGet`, `mapHas`,
// `mapSet`, `mapDelete`, `mapKeys`, `mapValues`, and `mapOf` in a position that knows its type.
// Split from `emit_expr.cpp`, which is near the 500-line limit.

#include "codegen_internal.hpp"

#include <string>
#include <utility>

namespace tessera::compiler::codegen::internal {
namespace {

ExprEmission fail(std::string message) {
    return ExprEmission{"", std::move(message)};
}

bool is_map_type(std::string_view type) {
    return type.rfind("map<string,", 0) == 0;
}

// The declared type of a state or prop reference, or empty for anything else.
std::string_view declared_type(const ir::Component& component, const ir::Expr& expr) {
    if (expr.kind != ir::ExprKind::Ref) {
        return {};
    }
    for (const ir::State& state : component.state) {
        if (state.id == expr.id) {
            return state.type;
        }
    }
    for (const ir::Prop& prop : component.props) {
        if ("prop::" + prop.name == expr.id) {
            return prop.type;
        }
    }
    return {};
}

} // namespace

bool is_map_call(const ir::Expr& expr, const ir::Component& component) {
    if (expr.kind != ir::ExprKind::Call) {
        return false;
    }
    if (expr.id == "mapGet" || expr.id == "mapHas" || expr.id == "mapSet" ||
        expr.id == "mapDelete" || expr.id == "mapKeys" || expr.id == "mapValues" ||
        expr.id == "mapOf") {
        return true;
    }
    // `set.has(x)` and `map.has(k)` lower to the same `includes` call, because lowering has no
    // types; the receiver's declared type decides here.
    return expr.id == "includes" && expr.operands.size() == 2 && expr.operands[0] &&
           is_map_type(declared_type(component, *expr.operands[0]));
}

ExprEmission emit_map_initializer(const ir::Expr& expr, const ir::Component& component,
                                  const LocalBindings& locals,
                                  std::span<const ir::RecordType> records) {
    if (expr.operands.size() % 2 != 0) {
        return fail("`mapOf` takes key and value pairs");
    }
    std::string text = "{";
    for (std::size_t i = 0; i < expr.operands.size(); i += 2) {
        if (!expr.operands[i] || !expr.operands[i + 1]) {
            return fail("a map literal entry is missing");
        }
        const ExprEmission key = emit_expr(*expr.operands[i], component, locals, records);
        if (!key.error.empty()) {
            return key;
        }
        const ExprEmission value = emit_expr(*expr.operands[i + 1], component, locals, records);
        if (!value.error.empty()) {
            return value;
        }
        text += (i == 0 ? "" : ", ") + std::string("{std::string(") + key.text + "), " +
                value.text + "}";
    }
    return ExprEmission{text + "}", {}};
}

ExprEmission emit_map_call(const ir::Expr& expr, const ir::Component& component,
                           const LocalBindings& locals, std::span<const ir::RecordType> records) {
    if (expr.id == "mapOf") {
        return fail("a map literal needs a typed position (a `useState` initial or a setter "
                    "argument); write it there");
    }
    const bool membership = expr.id == "includes" || expr.id == "mapHas";
    std::size_t arity = 2;
    if (expr.id == "mapSet") {
        arity = 3;
    } else if (expr.id == "mapKeys" || expr.id == "mapValues") {
        arity = 1;
    }
    if (expr.operands.size() != arity) {
        return fail("`" + expr.id + "` has the wrong number of arguments");
    }
    std::vector<std::string> args;
    for (const ir::ExprPtr& operand : expr.operands) {
        if (!operand) {
            return fail("`" + expr.id + "` has a missing argument");
        }
        ExprEmission arg = emit_expr(*operand, component, locals, records);
        if (!arg.error.empty()) {
            return arg;
        }
        args.push_back(std::move(arg.text));
    }
    const std::string_view receiver_type = declared_type(component, *expr.operands[0]);
    if (!receiver_type.empty() && !is_map_type(receiver_type)) {
        return fail("`" + expr.id + "` needs a `map<string,V>` receiver, but the reference is `" +
                    std::string(receiver_type) + "`");
    }
    // A receiver that is not a plain reference (a nested call) is itself a map expression.
    std::string text = "(" + args[0] + ")";
    if (membership || expr.id == "mapHas") {
        text += ".has(" + args[1] + ")";
    } else if (expr.id == "mapGet") {
        text += ".get(" + args[1] + ")";
    } else if (expr.id == "mapSet") {
        text += ".with(" + args[1] + ", " + args[2] + ")";
    } else if (expr.id == "mapDelete") {
        text += ".without(" + args[1] + ")";
    } else if (expr.id == "mapValues") {
        text += ".values()";
    } else {
        text += ".keys()";
    }
    return ExprEmission{std::move(text), {}};
}

} // namespace tessera::compiler::codegen::internal
