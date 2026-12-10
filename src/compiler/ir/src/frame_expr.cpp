// SPDX-License-Identifier: MIT

#include "tessera/compiler/ir/frame_expr.hpp"

#include <algorithm>
#include <string>

namespace tessera::compiler::ir {
namespace {

struct Function {
    std::string_view name;
    int arity;
};

constexpr Function kFunctions[] = {
    {"abs", 1}, {"min", 2},  {"max", 2},        {"clamp", 3}, {"floor", 1},
    {"ceil", 1}, {"sin", 1}, {"cos", 1},        {"tan", 1},   {"sqrt", 1},
    {"pow", 2},  {"mix", 3}, {"smoothstep", 3}, {"mod", 2},
};

constexpr std::string_view kBinary[] = {"+",  "-", "*", "/",  "%",  "<",
                                        "<=", ">", ">=", "==", "!=", "&&", "||"};

bool is_binary(std::string_view op) {
    return std::find(std::begin(kBinary), std::end(kBinary), op) != std::end(kBinary);
}

// Counts the ops of a clock reading subtree; an empty problem means supported.
std::size_t count(const Expr& e, std::string& problem) {
    if (!problem.empty()) {
        return 0;
    }
    if (!reads_stage_clock(e)) {
        return 1; // a constant: the host evaluates the subtree
    }
    const auto operand = [&](std::size_t i) -> std::size_t {
        if (i >= e.operands.size() || !e.operands[i]) {
            problem = "an operand is missing";
            return 0;
        }
        return count(*e.operands[i], problem);
    };
    switch (e.kind) {
    case ExprKind::Ref:
        return 1; // only a clock field reaches here
    case ExprKind::Unary:
        if (e.op == "+") {
            return operand(0);
        }
        if (e.op == "-" || e.op == "!") {
            return operand(0) + 1;
        }
        problem = "the unary operator `" + e.op + "`";
        return 0;
    case ExprKind::Binary:
        if (!is_binary(e.op)) {
            problem = "the operator `" + e.op + "`";
            return 0;
        }
        return operand(0) + operand(1) + 1;
    case ExprKind::Conditional:
        return operand(0) + operand(1) + operand(2) + 1;
    case ExprKind::Call: {
        const int arity = frame_function_arity(e.id);
        if (arity < 0) {
            problem = "the call `" + e.id + "` (allowed: abs, min, max, clamp, floor, ceil, sin, cos, tan, sqrt, pow, mix, smoothstep, mod)";
            return 0;
        }
        if (static_cast<int>(e.operands.size()) != arity) {
            problem = "`" + e.id + "` takes " + std::to_string(arity) + " argument(s)";
            return 0;
        }
        std::size_t total = 1;
        for (std::size_t i = 0; i < e.operands.size(); ++i) {
            total += operand(i);
        }
        return total;
    }
    case ExprKind::Literal:
        return 1;
    default:
        problem = "an array, record, template, list or message value";
        return 0;
    }
}

} // namespace

bool reads_stage_clock(const Expr& expr) {
    if (expr.kind == ExprKind::Ref && expr.id.rfind("stage::clock", 0) == 0) {
        return true;
    }
    for (const ExprPtr& operand : expr.operands) {
        if (operand && reads_stage_clock(*operand)) {
            return true;
        }
    }
    for (const TemplatePart& part : expr.parts) {
        if (part.expr && reads_stage_clock(*part.expr)) {
            return true;
        }
    }
    for (const RecordField& field : expr.fields) {
        if (field.value && reads_stage_clock(*field.value)) {
            return true;
        }
    }
    return false;
}

int frame_function_arity(std::string_view name) noexcept {
    for (const Function& f : kFunctions) {
        if (f.name == name) {
            return f.arity;
        }
    }
    return -1;
}

bool is_frame_function(std::string_view name) noexcept {
    return frame_function_arity(name) >= 0;
}

FrameExprCheck check_frame_expr(const Expr& expr) {
    FrameExprCheck result;
    std::string problem;
    result.ops = count(expr, problem);
    if (!problem.empty()) {
        result.ok = false;
        result.problem = "a frame expression may not use " + problem;
    } else if (result.ops > kMaxFrameExprOps) {
        result.ok = false;
        result.problem = "a frame expression has " + std::to_string(result.ops) +
                         " operations; the limit is " + std::to_string(kMaxFrameExprOps);
    }
    return result;
}

} // namespace tessera::compiler::ir
