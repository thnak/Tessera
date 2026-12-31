// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/length_math.hpp"

#include <cstdint>
#include <optional>
#include <string_view>

// A context-free evaluator for `calc()`, `min()`, `max()` and `clamp()` (CSS Values 4 section 10),
// for arguments that have no layout context: a `filter` function takes numbers, px lengths,
// percentages of 1 and angles, never a percentage of a box. Internal to the style library.
//
// Operands are typed. `+`, `-`, `min()`, `max()` and `clamp()` need operands of one type; `*` needs
// a number on at least one side and `/` a number on the right (never zero). `em`, `rem`, `vw` and
// the other units that need a context are rejected, so the caller drops the declaration.
namespace tessera::ui::style::detail {

enum class MathType : std::uint8_t {
    Number,
    Percent, // `value` is the percentage as written (50 for `50%`)
    Length,  // `value` is px
    Angle,   // `value` is degrees
};

struct MathValue {
    double value = 0.0;
    MathType type = MathType::Number;
};

// What a caller with no layout context may still resolve. Off by default, so `filter` and relative
// colours keep rejecting both.
struct MathOptions {
    // Pixels per `rem`; 0 rejects the unit. The engine's root font size does not vary.
    double rem_px = 0.0;
    // Accept the `infinity` constant (`calc(infinity * 1px)`), as the largest length in use.
    bool infinity = false;
};

// True when `text` (trimmed) starts with one of the four function names and an opening parenthesis.
[[nodiscard]] bool is_math_function(std::string_view text);

// Evaluates one whole math function; nullopt when it is malformed, mixes types, divides by zero,
// uses a context-dependent unit, nests past the depth budget or leaves a finite range.
[[nodiscard]] std::optional<MathValue> evaluate_math_function(std::string_view text,
                                                              MathOptions options = {});

// Compiles a math function that is a length only once a context is known: its operands are px,
// `em`, `rem`, `pt`, viewport units, container units, percentages of one basis and numbers. The
// type rules are those of `evaluate_math_function`; a percentage counts as a length, and the
// caller rejects `has_percent()` for a property with no basis at computed-value time. nullopt when
// it is malformed, is not a length, or is too long to evaluate.
[[nodiscard]] std::optional<LengthMathValue> compile_length_math(std::string_view text);

} // namespace tessera::ui::style::detail
