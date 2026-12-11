// SPDX-License-Identifier: MIT

#include "tessera/stage/frame.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <utility>

namespace tessera::stage {
namespace {

struct Arity {
    int pops;
    int pushes;
};

constexpr Arity arity_of(FrameOpCode code) noexcept {
    switch (code) {
    case FrameOpCode::constant:
    case FrameOpCode::clock_elapsed:
    case FrameOpCode::clock_delta:
    case FrameOpCode::clock_frame:
        return {0, 1};
    case FrameOpCode::neg:
    case FrameOpCode::logical_not:
    case FrameOpCode::sin:
    case FrameOpCode::cos:
    case FrameOpCode::tan:
    case FrameOpCode::abs:
    case FrameOpCode::floor:
    case FrameOpCode::ceil:
    case FrameOpCode::sqrt:
        return {1, 1};
    case FrameOpCode::select:
    case FrameOpCode::clamp:
    case FrameOpCode::mix:
    case FrameOpCode::smoothstep:
        return {3, 1};
    default:
        return {2, 1};
    }
}

// Every op returns a finite number so a program can never poison a transform with NaN.
double finite(double v) noexcept {
    return std::isfinite(v) ? v : 0.0;
}

double apply_binary(FrameOpCode code, double a, double b) noexcept {
    switch (code) {
    case FrameOpCode::add:
        return a + b;
    case FrameOpCode::sub:
        return a - b;
    case FrameOpCode::mul:
        return a * b;
    case FrameOpCode::div:
        return b == 0.0 ? 0.0 : a / b;
    case FrameOpCode::rem:
        return b == 0.0 ? 0.0 : std::fmod(a, b);
    case FrameOpCode::mod:
        return b == 0.0 ? 0.0 : a - b * std::floor(a / b);
    case FrameOpCode::less:
        return a < b ? 1.0 : 0.0;
    case FrameOpCode::less_equal:
        return a <= b ? 1.0 : 0.0;
    case FrameOpCode::greater:
        return a > b ? 1.0 : 0.0;
    case FrameOpCode::greater_equal:
        return a >= b ? 1.0 : 0.0;
    case FrameOpCode::equal:
        return a == b ? 1.0 : 0.0;
    case FrameOpCode::not_equal:
        return a != b ? 1.0 : 0.0;
    case FrameOpCode::logical_and:
        return (a != 0.0 && b != 0.0) ? 1.0 : 0.0;
    case FrameOpCode::logical_or:
        return (a != 0.0 || b != 0.0) ? 1.0 : 0.0;
    case FrameOpCode::min:
        return std::min(a, b);
    case FrameOpCode::max:
        return std::max(a, b);
    case FrameOpCode::pow:
        return std::pow(a, b);
    default:
        return 0.0;
    }
}

double apply_unary(FrameOpCode code, double a) noexcept {
    switch (code) {
    case FrameOpCode::neg:
        return -a;
    case FrameOpCode::logical_not:
        return a == 0.0 ? 1.0 : 0.0;
    case FrameOpCode::sin:
        return std::sin(a);
    case FrameOpCode::cos:
        return std::cos(a);
    case FrameOpCode::tan:
        return std::tan(a);
    case FrameOpCode::abs:
        return std::fabs(a);
    case FrameOpCode::floor:
        return std::floor(a);
    case FrameOpCode::ceil:
        return std::ceil(a);
    case FrameOpCode::sqrt:
        return a < 0.0 ? 0.0 : std::sqrt(a);
    default:
        return 0.0;
    }
}

} // namespace

std::string validate_program(const FrameProgram& program) {
    if (program.ops.empty()) {
        return "the program is empty";
    }
    if (program.ops.size() > kMaxFrameOps) {
        return "the program has " + std::to_string(program.ops.size()) +
               " operations; the limit is " + std::to_string(kMaxFrameOps);
    }
    int depth = 0;
    for (const FrameOp& op : program.ops) {
        const Arity a = arity_of(op.code);
        if (depth < a.pops) {
            return "the program pops an empty stack";
        }
        depth += a.pushes - a.pops;
        if (depth > static_cast<int>(kMaxFrameOps)) {
            return "the program stack is too deep";
        }
    }
    return depth == 1 ? std::string{} : std::string("the program must leave exactly one value");
}

bool reads_clock(const FrameProgram& program) noexcept {
    return std::any_of(program.ops.begin(), program.ops.end(), [](const FrameOp& op) {
        return op.code == FrameOpCode::clock_elapsed || op.code == FrameOpCode::clock_delta ||
               op.code == FrameOpCode::clock_frame;
    });
}

double evaluate_program(const FrameProgram& program, const StageClock& clock) noexcept {
    std::array<double, kMaxFrameOps> stack{};
    std::size_t sp = 0;
    for (const FrameOp& op : program.ops) {
        // The builder evaluates initial values before its walk validates the programs, and a host
        // may call this with any program, so a malformed one (underflow, or more pushes than the
        // stack holds) evaluates to 0 instead of indexing outside the stack.
        const Arity arity = arity_of(op.code);
        if (sp < static_cast<std::size_t>(arity.pops) ||
            sp - static_cast<std::size_t>(arity.pops) + static_cast<std::size_t>(arity.pushes) >
                stack.size()) {
            return 0.0;
        }
        switch (op.code) {
        case FrameOpCode::constant:
            stack[sp++] = op.value;
            break;
        case FrameOpCode::clock_elapsed:
            stack[sp++] = clock.elapsed;
            break;
        case FrameOpCode::clock_delta:
            stack[sp++] = clock.delta;
            break;
        case FrameOpCode::clock_frame:
            stack[sp++] = static_cast<double>(clock.frame);
            break;
        case FrameOpCode::select: {
            const double otherwise = stack[--sp];
            const double then = stack[--sp];
            const double test = stack[--sp];
            stack[sp++] = test != 0.0 ? then : otherwise;
            break;
        }
        case FrameOpCode::clamp: {
            const double hi = stack[--sp];
            const double lo = stack[--sp];
            const double x = stack[--sp];
            stack[sp++] = std::min(std::max(x, lo), std::max(lo, hi));
            break;
        }
        case FrameOpCode::mix: {
            const double t = stack[--sp];
            const double b = stack[--sp];
            const double a = stack[--sp];
            stack[sp++] = a + (b - a) * t;
            break;
        }
        case FrameOpCode::smoothstep: {
            const double x = stack[--sp];
            const double e1 = stack[--sp];
            const double e0 = stack[--sp];
            double t = 0.0;
            if (e1 != e0) {
                t = std::min(std::max((x - e0) / (e1 - e0), 0.0), 1.0);
            } else {
                t = x < e0 ? 0.0 : 1.0;
            }
            stack[sp++] = t * t * (3.0 - 2.0 * t);
            break;
        }
        case FrameOpCode::neg:
        case FrameOpCode::logical_not:
        case FrameOpCode::sin:
        case FrameOpCode::cos:
        case FrameOpCode::tan:
        case FrameOpCode::abs:
        case FrameOpCode::floor:
        case FrameOpCode::ceil:
        case FrameOpCode::sqrt: {
            const double a = stack[--sp];
            stack[sp++] = finite(apply_unary(op.code, a));
            break;
        }
        default: {
            const double b = stack[--sp];
            const double a = stack[--sp];
            stack[sp++] = finite(apply_binary(op.code, a, b));
            break;
        }
        }
    }
    return sp == 1 ? finite(stack[0]) : 0.0;
}

FrameStepStats FrameRuntime::step(StageScene& scene, const StageClock& clock,
                                  std::uint64_t op_budget) {
    FrameStepStats stats;
    for (FrameBinding& b : bindings_) {
        std::uint64_t cost = 0;
        for (std::uint8_t i = 0; i < b.components; ++i) {
            cost += b.programs[i].ops.size();
        }
        if (op_budget != 0 && stats.ops + cost > op_budget) {
            ++stats.skipped;
            continue;
        }
        stats.ops += cost;
        ++stats.evaluated;
        std::array<float, 4> v{};
        for (std::uint8_t i = 0; i < b.components; ++i) {
            double x = evaluate_program(b.programs[i], clock);
            if (b.clamp[0] != b.clamp[1]) {
                x = std::min(std::max(x, b.clamp[0]), b.clamp[1]);
            }
            v[i] = static_cast<float>(x);
        }
        if (b.written && v == b.last) {
            continue;
        }
        b.last = v;
        b.written = true;
        FieldValue value;
        if (b.field == Field::visible) {
            value = FieldValue::integer(v[0] != 0.0F ? 1U : 0U);
        } else {
            value.f = v;
        }
        if (scene.set(b.handle, b.field, value)) {
            ++stats.written;
        }
    }
    return stats;
}

} // namespace tessera::stage
