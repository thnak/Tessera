// SPDX-License-Identifier: MIT

#include "tessera/compiler/ir/frame_compile.hpp"
#include "tessera/compiler/ir/frame_expr.hpp"

#include <string_view>
#include <utility>
#include <variant>

namespace tessera::compiler::ir {
namespace {

using stage::FrameOpCode;

struct Compiler {
    CompiledFrame out;

    void emit(FrameOpCode code, double value = 0.0) {
        out.program.ops.push_back({code, value});
    }

    void leaf(const Expr& e) {
        if (e.kind == ExprKind::Literal) {
            if (const auto* i = std::get_if<std::int64_t>(&e.literal)) {
                emit(FrameOpCode::constant, static_cast<double>(*i));
                return;
            }
            if (const auto* d = std::get_if<double>(&e.literal)) {
                emit(FrameOpCode::constant, *d);
                return;
            }
            if (const auto* b = std::get_if<bool>(&e.literal)) {
                emit(FrameOpCode::constant, *b ? 1.0 : 0.0);
                return;
            }
        }
        out.inputs.push_back({out.program.ops.size(), &e});
        emit(FrameOpCode::constant, 0.0);
    }

    static bool binary_code(std::string_view op, FrameOpCode& code) {
        struct Row {
            std::string_view op;
            FrameOpCode code;
        };
        constexpr Row rows[] = {
            {"+", FrameOpCode::add},
            {"-", FrameOpCode::sub},
            {"*", FrameOpCode::mul},
            {"/", FrameOpCode::div},
            {"%", FrameOpCode::rem},
            {"<", FrameOpCode::less},
            {"<=", FrameOpCode::less_equal},
            {">", FrameOpCode::greater},
            {">=", FrameOpCode::greater_equal},
            {"==", FrameOpCode::equal},
            {"!=", FrameOpCode::not_equal},
            {"&&", FrameOpCode::logical_and},
            {"||", FrameOpCode::logical_or},
        };
        for (const Row& r : rows) {
            if (r.op == op) {
                code = r.code;
                return true;
            }
        }
        return false;
    }

    static bool function_code(std::string_view name, FrameOpCode& code) {
        struct Row {
            std::string_view name;
            FrameOpCode code;
        };
        constexpr Row rows[] = {
            {"abs", FrameOpCode::abs},
            {"min", FrameOpCode::min},
            {"max", FrameOpCode::max},
            {"clamp", FrameOpCode::clamp},
            {"floor", FrameOpCode::floor},
            {"ceil", FrameOpCode::ceil},
            {"sin", FrameOpCode::sin},
            {"cos", FrameOpCode::cos},
            {"tan", FrameOpCode::tan},
            {"sqrt", FrameOpCode::sqrt},
            {"pow", FrameOpCode::pow},
            {"mix", FrameOpCode::mix},
            {"smoothstep", FrameOpCode::smoothstep},
            {"mod", FrameOpCode::mod},
        };
        for (const Row& r : rows) {
            if (r.name == name) {
                code = r.code;
                return true;
            }
        }
        return false;
    }

    void walk(const Expr& e) {
        if (!reads_stage_clock(e)) {
            leaf(e);
            return;
        }
        switch (e.kind) {
        case ExprKind::Ref:
            if (e.id == "stage::clock.elapsed") {
                emit(FrameOpCode::clock_elapsed);
            } else if (e.id == "stage::clock.delta") {
                emit(FrameOpCode::clock_delta);
            } else {
                emit(FrameOpCode::clock_frame);
            }
            return;
        case ExprKind::Unary:
            walk(*e.operands[0]);
            if (e.op == "-") {
                emit(FrameOpCode::neg);
            } else if (e.op == "!") {
                emit(FrameOpCode::logical_not);
            }
            return;
        case ExprKind::Binary: {
            FrameOpCode code{};
            (void)binary_code(e.op, code);
            walk(*e.operands[0]);
            walk(*e.operands[1]);
            emit(code);
            return;
        }
        case ExprKind::Conditional:
            walk(*e.operands[0]);
            walk(*e.operands[1]);
            walk(*e.operands[2]);
            emit(FrameOpCode::select);
            return;
        case ExprKind::Call: {
            FrameOpCode code{};
            (void)function_code(e.id, code);
            for (const ExprPtr& arg : e.operands) {
                walk(*arg);
            }
            emit(code);
            return;
        }
        default:
            return; // check_frame_expr rejected it before
        }
    }
};

} // namespace

CompiledFrame compile_frame_expr(const Expr& expr) {
    Compiler c;
    if (reads_stage_clock(expr)) {
        const FrameExprCheck check = check_frame_expr(expr);
        if (!check.ok) {
            c.out.error = check.problem;
            return std::move(c.out);
        }
    }
    c.walk(expr);
    return std::move(c.out);
}

} // namespace tessera::compiler::ir
