// SPDX-License-Identifier: MIT

// The side table of `calc(<percentage> +/- <length>)` gradient stop positions (#1881).

#include "tessera/foundation/value/gradient.hpp"

#include <algorithm>
#include <deque>
#include <limits>
#include <mutex>

namespace tessera::ui::style {
namespace {

using Fractions = std::array<float, kMaxGradientStops>;

struct MixedEntry {
    std::uint8_t mask = 0;
    Fractions fractions{};
    friend bool operator==(const MixedEntry&, const MixedEntry&) = default;
};

struct MixedPool {
    std::mutex mutex;
    // A deque keeps references stable while it grows, and ids are 1-based so 0 means "none".
    std::deque<MixedEntry> entries;
};

MixedPool& pool() {
    static MixedPool instance;
    return instance;
}

} // namespace

std::uint16_t intern_mixed_stops(std::uint8_t mask, const Fractions& fractions) {
    MixedEntry wanted;
    wanted.mask = mask;
    for (std::size_t index = 0; index < kMaxGradientStops; ++index) {
        // Only a mixed stop's fraction is meaningful; zeroing the rest makes equal values equal.
        wanted.fractions[index] = (mask & (1U << index)) != 0 ? fractions[index] : 0.0f;
    }
    MixedPool& table = pool();
    const std::lock_guard<std::mutex> lock(table.mutex);
    for (std::size_t index = 0; index < table.entries.size(); ++index) {
        if (table.entries[index] == wanted) {
            return static_cast<std::uint16_t>(index + 1);
        }
    }
    if (table.entries.size() >= std::numeric_limits<std::uint16_t>::max()) {
        return 0;
    }
    table.entries.push_back(wanted);
    return static_cast<std::uint16_t>(table.entries.size());
}

bool mixed_stop_fraction(std::uint16_t id, std::size_t stop, float& fraction) {
    if (id == 0 || stop >= kMaxGradientStops) {
        return false;
    }
    MixedPool& table = pool();
    const std::lock_guard<std::mutex> lock(table.mutex);
    if (id > table.entries.size() || (table.entries[id - 1].mask & (1U << stop)) == 0) {
        return false;
    }
    fraction = table.entries[id - 1].fractions[stop];
    return true;
}

} // namespace tessera::ui::style
