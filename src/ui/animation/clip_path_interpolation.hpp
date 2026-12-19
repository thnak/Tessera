// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/clip_path_values.hpp"

#include <optional>
#include <string>
#include <string_view>

// `clip-path` basic-shape interpolation (CSS Shapes 1, "Interpolating basic shapes"; ADR-068
// slice 6, issue #674; typed form ADR-085 slice 7).
//
// Two shapes of the same function interpolate component by component: `inset()` (its four edges and
// four corner radii), `circle()` and `ellipse()` (radii and centre) and `polygon()` (every vertex,
// when both have the same vertex count and the same fill rule). Everything else cannot: `none`
// against a shape, two different functions, polygons of different size or fill rule, a pair of
// lengths in different units that is not zero, `url()`, `path()` and any value this reader does not
// understand. The caller keeps its discrete 50 % switch for those, which is what CSS specifies.
//
// The steady path interpolates the typed `ClipPathValue` with `interpolate_clip_path_typed`; the
// text overloads parse the value once through the same grammar and are kept for untyped holes and
// tests.
namespace tessera::ui::animation {

// Typed interpolation of two parsed basic shapes at progress `t`; nullopt when the pair is not
// interpolable (different kind/shape size/fill rule, a mismatched unit that is not zero).
[[nodiscard]] std::optional<style::ClipPathValue>
interpolate_clip_path_typed(const style::ClipPathValue& from, const style::ClipPathValue& to,
                            double t);

// Writes a typed shape back as `clip-path` text, in the interpolator's normalised spelling; empty
// or `none` prints `none`.
void format_clip_path_typed_into(std::string& out, const style::ClipPathValue& value);

// The interpolated shape at progress `t` as a `clip-path` value, or nullopt when `from` and `to`
// are not both interpolable shapes of the same kind. `t` outside [0, 1] extrapolates like every
// other interpolated property, except that a radius is clamped at zero (a negative radius is not a
// shape).
[[nodiscard]] std::optional<std::string> interpolate_clip_path(std::string_view from,
                                                               std::string_view to, double t);

// The retained form: the interpolated shape written into `out` in place (its buffer is reused).
// Returns false exactly when `interpolate_clip_path` would return nullopt, and leaves `out`
// unchanged then.
bool interpolate_clip_path_into(std::string& out, std::string_view from, std::string_view to,
                                double t);

} // namespace tessera::ui::animation
