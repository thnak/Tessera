// SPDX-License-Identifier: MIT
//
// A length whose math function mixes a percentage with other units. The percentage basis is only
// known while a formatting context lays the box out, so the function is kept: its other operands
// are resolved to px when the style is resolved, and `Length::Kind::Calc` holds a handle to that
// program. Programs are shared by content and counted, so `Length` stays eight bytes, equal
// expressions compare equal, and a handle stays valid while any `CalcHold` names it.

#pragma once

#include "length_types.hpp"
#include "tessera/foundation/value/length_math.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace tessera::ui::layout {

struct CalcRefs;

// Keeps the handles inside one resolved style alive, beside the style and not in it: the
// `Length` values compare the handles, and the style has a fixed size budget.
struct CalcHold {
    std::shared_ptr<const CalcRefs> refs;
};

// Collects the handles made while one style is resolved, on the calling thread.
class CalcScope {
public:
    CalcScope() noexcept;
    ~CalcScope();
    CalcScope(const CalcScope&) = delete;
    CalcScope& operator=(const CalcScope&) = delete;

    // The collected handles, chained to `inherited` so values copied from it stay valid too.
    [[nodiscard]] CalcHold take(const CalcHold& inherited = {});

private:
    friend Length make_calc_length(style::LengthMathValue&&, bool);
    CalcScope* previous_;
    std::vector<std::uint32_t> ids_;
};

// A `Calc` length for `program`, whose only context left is the percentage basis (a `Percent` op);
// every `Length` op is already in px. `clamp_zero` is set for a property that cannot be negative.
// `Invalid` outside a `CalcScope`, or past the cap on live programs.
[[nodiscard]] Length make_calc_length(style::LengthMathValue&& program, bool clamp_zero);

// px against `basis`; NaN when the basis is indefinite or the result is not finite, which makes
// the declaration behave as unset.
[[nodiscard]] float resolve_calc(const Length& length, float basis) noexcept;

// Programs some style still names.
[[nodiscard]] std::size_t live_calc_programs() noexcept;

} // namespace tessera::ui::layout
