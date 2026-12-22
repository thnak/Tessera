// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <limits>

namespace tessera::compiler::eval {

// The total work of many evaluations, for a host that runs source it did not write (ADR-127 rule
// 2). `Evaluator::Budget::max_steps` bounds one expression, because the caller resets it for each
// one; a tree holds thousands of expressions, so only a counter nobody resets bounds the tree. One
// unit is one expression node evaluated, one budget step, or about a kilobyte of copied value, so
// the count follows the time an evaluation takes. The meter is shared by every evaluator of one
// build and outlives them.
struct WorkMeter {
    std::size_t limit = 0; // 0: count, never refuse
    std::size_t used = 0;

    void note(std::size_t units) noexcept {
        used += units < std::numeric_limits<std::size_t>::max() - used
                    ? units
                    : std::numeric_limits<std::size_t>::max() - used;
    }
    [[nodiscard]] bool spent() const noexcept {
        return limit != 0 && used > limit;
    }
};

} // namespace tessera::compiler::eval
