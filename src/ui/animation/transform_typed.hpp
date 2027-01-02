// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/transform_types.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"
#include "tessera/ui/style/syntax/parser.hpp"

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
// identity: the text goes into `sampled` and, when `out` is given, the values into `out`. A px/%
// pair takes the nearer endpoint. False for any other property or an unreadable endpoint.
[[nodiscard]] bool blend_individual_transform(style::Declaration& sampled,
                                              const style::Declaration& from,
                                              const style::Declaration& to, double t,
                                              style::IndividualTransformValues* out);

// Reads a longhand whose text composition rewrote back into `out`.
void read_individual_transform(const style::Declaration& declaration,
                               style::IndividualTransformValues& out);

// Whether `style` declares any transform-family property.
[[nodiscard]] bool has_transform_values(const style::ComputedStyle& style);

// The parsed transform-family values of `style`: its typed aggregates, and for the values the
// cascade left as text (relative units) one parse here, when the style changes.
void read_transform_basis(const style::ComputedStyle& style, style::TransformBasis& out);

} // namespace tessera::ui::animation
