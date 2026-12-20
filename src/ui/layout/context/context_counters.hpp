// SPDX-License-Identifier: MIT
//
// Per-context layout counters (ADR-143 section 3.7). They live on the layout store and are always
// on: an increment of a field, not an event subscription. Slice 7 publishes them as the perf
// counters that replace the old engine's per-node counters; until then nothing reads them but the
// tests.

#pragma once

#include "context/context_types.hpp"

#include <array>
#include <cstdint>

namespace tessera::ui::layout::ctx {

struct ContextCounters {
    // A context ran `PerformLayout` (a miss), per kind.
    std::array<std::uint32_t, kContextKindCount> computed{};
    // A context ran `ComputeSize` (a miss), per kind.
    std::array<std::uint32_t, kContextKindCount> measured{};
    // The dispatcher answered from the cache, layout or measure, per kind (hidden is always a hit).
    std::array<std::uint32_t, kContextKindCount> cache_hit{};
    // Calls into `compute_child_layout`.
    std::uint32_t dispatched = 0;

    void reset() noexcept {
        *this = ContextCounters{};
    }
    [[nodiscard]] std::uint32_t
    total(const std::array<std::uint32_t, kContextKindCount>& of) const noexcept {
        std::uint32_t sum = 0;
        for (const std::uint32_t value : of) {
            sum += value;
        }
        return sum;
    }
};

} // namespace tessera::ui::layout::ctx
