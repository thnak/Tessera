// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>

namespace tessera::rendering::gpu {

// A clockwise turn in steps of 90 degrees, as seen on a screen (y points down).
enum class QuarterTurn : std::uint8_t { None, Cw90, Cw180, Cw270 };

// Whether a turned picture has its width and height exchanged.
[[nodiscard]] constexpr bool swaps_axes(QuarterTurn turn) noexcept {
    return turn == QuarterTurn::Cw90 || turn == QuarterTurn::Cw270;
}

} // namespace tessera::rendering::gpu
