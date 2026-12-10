// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/ir/expr.hpp"

#include <cstddef>
#include <string>
#include <string_view>

// The frame-expression grammar of ADR-126 (docs/design/stage/expressions-and-pipeline.md section
// 4), shared by the IR validator, the lowering diagnostics, the evaluator hookup and codegen so one
// definition decides what a Stage prop may compute from the clock.
//
// An expression that does not read the clock is an ordinary pure expression: the host evaluates it
// and the Stage sees one constant (so it keeps the IR numeric rules). An expression that reads
// the clock (`stage::clock.elapsed`, `.delta` or `.frame`) must stay inside the grammar below and
// compile to a stack program of at most kMaxFrameExprOps operations.

namespace tessera::compiler::ir {

inline constexpr std::size_t kMaxFrameExprOps = 64;

// True when `expr` reads `stage::clock.<field>` anywhere.
[[nodiscard]] bool reads_stage_clock(const Expr& expr);

// A function a frame expression may call: abs, min, max, clamp, floor, ceil, sin, cos, tan, sqrt,
// pow, mix, smoothstep and mod. -1 when `name` is not one, else its argument count.
[[nodiscard]] int frame_function_arity(std::string_view name) noexcept;
[[nodiscard]] bool is_frame_function(std::string_view name) noexcept;

struct FrameExprCheck {
    bool ok = true;
    std::size_t ops = 0;  // stack operations the compiled program has
    std::string problem;  // the construct that is outside the grammar, or the limit that is hit
};

// Checks a clock reading expression against the grammar and counts its operations. A subtree that
// does not read the clock counts as one operation (a constant), whatever it is.
[[nodiscard]] FrameExprCheck check_frame_expr(const Expr& expr);

} // namespace tessera::compiler::ir
