// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// The data of a frame expression (ADR-126 slice 1, docs/design/stage/expressions-and-pipeline.md
// section 4): a small stack program. It lives in its own header that includes nothing but the
// standard library, so the IR layer (which may include no project header but this deliberate
// exception, as for tessera/compiler/spelling.hpp) can compile a frame expression into it.
// Validating and evaluating a program, and binding it to a scene, are in frame.hpp.

namespace tessera::stage {

// The hard cap of the grammar: a program with more ops is a compile error in the front end and is
// refused by validate_program here.
inline constexpr std::size_t kMaxFrameOps = 64;

// One numeric stack op. Booleans are 0 and 1. Every op is total: a division by zero, a negative
// square root and a non-finite result evaluate to 0, so a program never raises a floating point
// exception and a replay is deterministic.
enum class FrameOpCode : std::uint8_t {
    constant, // push value
    clock_elapsed,
    clock_delta,
    clock_frame,
    add,
    sub,
    mul,
    div,
    rem, // the JavaScript % (sign of the dividend)
    neg,
    logical_not,
    less,
    less_equal,
    greater,
    greater_equal,
    equal,
    not_equal,
    logical_and,
    logical_or,
    select, // pops else, then, test; pushes test != 0 ? then : else
    sin,
    cos,
    tan,
    abs,
    min,
    max,
    clamp, // pops hi, lo, x
    floor,
    ceil,
    sqrt,
    pow,
    mix,        // pops t, b, a; pushes a + (b - a) * t
    smoothstep, // pops x, edge1, edge0
    mod,        // the floored modulo (sign of the divisor)
};

struct FrameOp {
    FrameOpCode code = FrameOpCode::constant;
    double value = 0.0; // constant only

    friend bool operator==(const FrameOp&, const FrameOp&) = default;
};

struct FrameProgram {
    std::vector<FrameOp> ops;

    friend bool operator==(const FrameProgram&, const FrameProgram&) = default;
};

} // namespace tessera::stage
