// SPDX-License-Identifier: MIT

#pragma once

#include <string>
#include <string_view>

namespace tessera::ui::animation {

// Interpolates two `stroke-dasharray` values into `out` (space-separated px lengths), returning
// false when the pair is discrete. SVG 2 section 13.5.3 repeats the shorter list until both have
// the same length; `none` to a list is discrete, as is an unparseable endpoint.
[[nodiscard]] bool interpolate_dash_array_into(std::string& out, std::string_view from,
                                               std::string_view to, double t);

} // namespace tessera::ui::animation
