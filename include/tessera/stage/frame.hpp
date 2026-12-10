// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/stage/scene.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// Frame expressions (ADR-126 slice 1, docs/design/stage/expressions-and-pipeline.md section 4): a
// prop whose value reads the Stage clock is lowered to a small stack program that the Stage
// evaluates once per fixed step. There is no per-frame callback (ADR-090): time is a typed input to
// a pure, bounded function. A program is data (an array of ops), so evaluating it allocates
// nothing, runs in a tight loop and cannot loop or recurse.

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

// Scene time at one fixed step. Under reduced motion the host passes the zero clock, so a clock
// driven Stage is static (design section 4).
struct StageClock {
    double elapsed = 0.0; // seconds of scene time
    double delta = 0.0;   // the fixed step
    std::uint64_t frame = 0;
};

// Empty when the program is well formed: at most kMaxFrameOps ops, the stack never underflows,
// never exceeds kMaxFrameOps entries and ends with exactly one value.
[[nodiscard]] std::string validate_program(const FrameProgram& program);

// True when a program reads the clock (otherwise it is a constant expression).
[[nodiscard]] bool reads_clock(const FrameProgram& program) noexcept;

// Evaluates a validated program. Allocation free; the result is always finite.
[[nodiscard]] double evaluate_program(const FrameProgram& program, const StageClock& clock) noexcept;

// One prop of one object whose components come from programs.
struct FrameBinding {
    Handle handle{};
    Field field = Field::position;
    std::uint8_t components = 1;               // 1 to 4
    std::array<FrameProgram, 4> programs{};    // one per component
    std::array<double, 2> clamp{0.0, 0.0};     // min and max of each component (min == max: none)
    std::string path;                          // "Stage/Group[0]" and the prop, for diagnostics
    std::array<float, 4> last{};               // the value last written
    bool written = false;
};

struct FrameStepStats {
    std::uint32_t evaluated = 0; // bindings evaluated this step
    std::uint32_t written = 0;   // bindings whose value changed and was written
    std::uint32_t skipped = 0;   // bindings left at their last value because the budget ended
    std::uint64_t ops = 0;       // ops executed
};

// Evaluates every binding in slot order once per fixed step and writes the changed ones through
// StageScene::set, so only a changed value raises a dirty domain. A positive op budget ends the
// step deterministically (the remaining bindings keep their last value); 0 means no budget.
class FrameRuntime {
public:
    void bind(std::vector<FrameBinding> bindings) {
        bindings_ = std::move(bindings);
    }
    // A Stage with at least one active program is "clock driven": it needs a continuous frame at
    // the tier cap while it is visible.
    [[nodiscard]] bool clock_driven() const noexcept {
        return !bindings_.empty();
    }
    [[nodiscard]] std::size_t binding_count() const noexcept {
        return bindings_.size();
    }
    FrameStepStats step(StageScene& scene, const StageClock& clock, std::uint64_t op_budget = 0);

private:
    std::vector<FrameBinding> bindings_;
};

} // namespace tessera::stage
