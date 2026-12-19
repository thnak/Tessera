// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/background_layers.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::style {

// Parses a `background-image` value: a comma-separated list of `linear-gradient()` and `none`.
// Returns nullopt when any layer is outside that grammar (a `url()`, a radial/conic gradient, a
// `repeating-*`, more than `kMaxBackgroundLayers` layers, or an empty list), so the caller reports
// the value instead of painting a guess. `none` alone is a valid, empty list.
[[nodiscard]] std::optional<BackgroundLayerList> parse_background_layers(std::string_view text);

// The value text of a list, in CSS order, so a parsed list round-trips through the parser. Used by
// the interpolator and by diagnostics.
[[nodiscard]] std::string format_background_layers(const BackgroundLayerList& list);

// Interpolates two `background-image` values at progress `t` (CSS Images 4 section 3.1,
// "interpolate the image list"). The shorter list is padded with `none` layers at the **bottom**,
// so a layer added on top fades in instead of snapping; a `none` paired with a gradient becomes
// that gradient with every stop's alpha at 0, which is the transparent image `none` denotes. Two
// gradients interpolate their angle along the shorter arc and their stops pairwise, padding the
// shorter stop list by repeating its last stop, as CSS does. Returns nullopt when either value is
// not a layer list, so the caller keeps its discrete switch.
[[nodiscard]] std::optional<std::string>
interpolate_background_layers(std::string_view from, std::string_view to, double t);

} // namespace tessera::ui::style
