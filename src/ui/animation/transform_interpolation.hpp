// SPDX-License-Identifier: MIT

#pragma once

#include <optional>
#include <string>
#include <string_view>

// `transform` interpolation (CSS Transforms 1, "Interpolation of transforms"; issue #1068).
//
// Two function lists with the same functions in the same order animate function by function: every
// argument interpolates as a number or length, so `rotate(0deg)` to `rotate(360deg)` turns through
// the whole circle instead of holding the first value until the half-way switch. `none` pairs with
// the identity of the other list (`scale` 1, everything else 0), so a transform fades in. Lists of
// different shapes would need matrix decomposition, which this engine does not do; those, and any
// value this parser does not understand, return nullopt and the caller keeps its discrete switch.
namespace tessera::ui::animation {

// The interpolated list at progress `t`, or nullopt when `from` and `to` are not interpolable
// transform lists. `t` outside [0, 1] extrapolates, like every other interpolated property.
[[nodiscard]] std::optional<std::string> interpolate_transform(std::string_view from,
                                                               std::string_view to, double t);

// The retained form: the interpolated list written into `out` in place (its buffer is reused, so
// a caller sampling into a retained declaration allocates nothing per sample). Returns false
// exactly when `interpolate_transform` would return nullopt, and leaves `out` unchanged then.
bool interpolate_transform_into(std::string& out, std::string_view from, std::string_view to,
                                double t);

} // namespace tessera::ui::animation
