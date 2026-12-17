// SPDX-License-Identifier: MIT

#pragma once

#include <string>
#include <string_view>

// Length-list interpolation for the background geometry longhands (issue #1883 slice 5). CSS
// interpolates `background-size` and `background-position` lists token by token when the two lists
// have the same layer and token shape; anything that cannot be paired holds the discrete switch the
// keyframe sampler already uses.
namespace tessera::ui::animation {

// Writes the blended value into `out` and returns true when `from` and `to` interpolate; returns
// false (leaving `out` unspecified) when the pair is discrete. Each token pair is kept when the
// tokens are equal, or blended linearly when both are numbers with the same unit. `t` outside
// [0, 1] extrapolates.
[[nodiscard]] bool interpolate_layer_length_list_into(std::string& out, std::string_view from,
                                                      std::string_view to, double t);

} // namespace tessera::ui::animation
