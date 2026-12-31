// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/typed_value.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

// A `calc()`/`min()`/`max()`/`clamp()` whose value depends on a context (the font size, the
// viewport or a query container), kept as a postfix program so layout and the cascade evaluate it
// with no text parse. A constant function folds to a scalar at prepare and never gets here.
namespace tessera::ui::style {

// The compiler refuses a longer program, or one that needs a deeper stack, so evaluation uses a
// fixed array and allocates nothing on a layout path.
inline constexpr std::size_t kMaxLengthMathOps = 64;
inline constexpr std::size_t kMaxLengthMathStack = 32;

struct LengthMathOp {
    enum class Code : std::uint8_t {
        Number,  // push `value`
        Length,  // push `value` in `unit`, resolved to px
        Percent, // push `value` percent of the percentage basis
        Add,
        Sub,
        Mul,
        Div,
        Min, // of the top `count` values
        Max,
        Clamp, // minimum, preferred, maximum
    };

    Code code = Code::Number;
    Unit unit = Unit::None;
    std::uint8_t count = 0;
    float value = 0.0f;

    bool operator==(const LengthMathOp&) const = default;
};

struct LengthMathValue {
    std::vector<LengthMathOp> ops;

    [[nodiscard]] bool has_percent() const noexcept {
        for (const LengthMathOp& op : ops) {
            if (op.code == LengthMathOp::Code::Percent) {
                return true;
            }
        }
        return false;
    }

    bool operator==(const LengthMathValue&) const = default;
};

} // namespace tessera::ui::style
