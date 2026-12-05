// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/animation/animation_shorthand.hpp"
#include "tessera/ui/animation/keyframes.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::animation {

// Applies an `animation-composition` list (`replace`, `add`, `accumulate`, cycled over the specs
// like every animation longhand). Returns false and leaves the specs untouched when the list is
// invalid.
bool apply_animation_compositions(std::vector<AnimationSpec>& animations, std::string_view text);

// The value of `property` once an effect value is composed onto the underlying value (CSS
// Animations 2 section 4). `add` and `accumulate` agree for numbers, lengths and colours (a sum);
// they differ for a `transform` list: `add` appends the effect's functions, `accumulate` sums
// matching functions (scale as a + b - 1) and appends the rest. Returns nullopt for a value pair
// that cannot be composed (a keyword, a unit mismatch, `replace`), which the caller treats as
// replace.
std::optional<std::string> compose_values(std::string_view property, std::string_view underlying,
                                          std::string_view effect, Composition mode);

} // namespace tessera::ui::animation
