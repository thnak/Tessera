// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/transform_types.hpp"

#include <optional>
#include <string>
#include <string_view>

// Typed `transform` interpolation (ADR-085 slice 7f): keyframe sampling interpolates two parsed
// transform lists function by function in typed form, so the steady-frame sampling and paint
// capture paths never re-parse the authored CSS text. `from`/`to` are the parsed lists; a `none`
// endpoint is an empty list (count 0), matching the text interpolator's identity pairing. Returns
// nullopt when the pair is not interpolable (different shapes/units, a matrix, a list too long).
namespace tessera::ui::animation {

[[nodiscard]] std::optional<style::TransformValue>
interpolate_transform_typed(const style::TransformValue& from, const style::TransformValue& to,
                            double t);

// Formats an interpolated typed list back to CSS text for the sample's declaration value (the
// transition/style bridge text consumers); empty or invalid lists format as `none`.
void format_transform_typed_into(std::string& out, const style::TransformValue& value);

// Samples the `translate`, `rotate` and `scale` longhands component by component, `none` being the
// identity. Writes the blend into `out`; false for any other property, for a value that does not
// parse, and for a px/% pair, which stay discrete.
[[nodiscard]] bool interpolate_individual_transform_into(std::string& out,
                                                         std::string_view property,
                                                         std::string_view from, std::string_view to,
                                                         double t);

} // namespace tessera::ui::animation
