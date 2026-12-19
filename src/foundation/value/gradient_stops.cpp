// SPDX-License-Identifier: MIT

// Colour-stop position resolution: the CSS Images fix-up a painter runs once the line length is
// known, and the reference repeating-ramp expansion. The gradient grammar is in the style `values`
// area; the mixed (`calc(% +/- px)`) side table is `gradient_mixed.cpp`.

#include "tessera/foundation/value/gradient.hpp"

#include <algorithm>
#include <array>
#include <optional>

namespace tessera::ui::style {
namespace detail {

void fix_up_stop_offsets(std::array<std::optional<float>, kMaxGradientStops>& positions,
                         std::size_t count) {
    if (count == 0) {
        return;
    }
    if (!positions[0]) {
        positions[0] = 0.0f;
    }
    if (!positions[count - 1]) {
        positions[count - 1] = 1.0f;
    }
    float highest = positions[0].value();
    for (std::size_t index = 1; index < count; ++index) {
        if (positions[index]) {
            positions[index] = std::max(*positions[index], highest);
            highest = *positions[index];
        }
    }
    for (std::size_t index = 1; index + 1 < count; ++index) {
        if (positions[index]) {
            continue;
        }
        std::size_t next = index + 1;
        while (!positions[next]) {
            ++next;
        }
        const float from = positions[index - 1].value();
        const float step = (*positions[next] - from) / static_cast<float>(next - index + 1);
        for (std::size_t fill = index; fill < next; ++fill) {
            positions[fill] = from + step * static_cast<float>(fill - index + 1);
        }
    }
}

} // namespace detail

void resolve_stop_positions(GradientStopValue* stops, std::size_t count, StopPositions& positions,
                            float line_length_px) {
    if (!positions.pending()) {
        positions = StopPositions{};
        return;
    }
    count = std::min(count, kMaxGradientStops);
    const float length = line_length_px > 0.0f ? line_length_px : 1.0f;
    std::array<std::optional<float>, kMaxGradientStops> fractions;
    for (std::size_t index = 0; index < count; ++index) {
        const unsigned bit = 1U << index;
        if ((positions.auto_mask & bit) != 0) {
            continue;
        }
        if (float percent = 0.0f; mixed_stop_fraction(positions.mixed_id, index, percent)) {
            // `calc(<percentage> +/- <length>)`: the offset holds the px part (#1881).
            fractions[index] = percent + stops[index].offset / length;
            continue;
        }
        fractions[index] =
            (positions.length_mask & bit) != 0 ? stops[index].offset / length : stops[index].offset;
    }
    detail::fix_up_stop_offsets(fractions, count);
    for (std::size_t index = 0; index < count; ++index) {
        stops[index].offset = fractions[index].value();
    }
    positions = StopPositions{};
}

std::size_t expand_repeating_stops(GradientStopValue* stops, std::size_t count) {
    // The destination holds kMaxRepeatingStops entries, so a longer authored ramp cannot be copied
    // into the cycle buffer; it is truncated to what fits rather than read past the end.
    count = std::min(count, kMaxRepeatingStops);
    if (count < 2) {
        return count;
    }
    // The authored ramp is one cycle: its period is the span from the first to the last offset. A
    // zero or negative period cannot repeat, so the ramp is left as authored.
    const float period = stops[count - 1].offset - stops[0].offset;
    if (!(period > 0.0f)) {
        return count;
    }
    // The cycle is repeated forwards and backwards from the authored one until it spans 0..1. The
    // authored ramp is copied first, because the expansion writes over the same array.
    std::array<GradientStopValue, kMaxRepeatingStops> cycle{};
    for (std::size_t index = 0; index < count; ++index) {
        cycle[index] = stops[index];
    }
    const float base = cycle[0].offset;
    // How many whole cycles fit before the authored one starts, and after it ends.
    const int before = static_cast<int>((base - 0.0f) / period);
    const int after = static_cast<int>((1.0f - cycle[count - 1].offset) / period);
    std::size_t written = 0;
    const auto emit_cycle = [&](int shift) {
        for (std::size_t index = 0; index < count && written < kMaxRepeatingStops; ++index) {
            GradientStopValue stop = cycle[index];
            stop.offset += static_cast<float>(shift) * period;
            stops[written++] = stop;
        }
    };
    for (int shift = -before; shift <= after && written < kMaxRepeatingStops; ++shift) {
        emit_cycle(shift);
    }
    return written;
}

} // namespace tessera::ui::style
