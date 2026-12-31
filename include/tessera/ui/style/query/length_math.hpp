// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/length_math.hpp"

#include <optional>

// Resolving a length unit, or a math function over several, against the context it needs. Layout
// (box lengths) and the style tree (`font-size`) share it, so the two cannot disagree.
namespace tessera::ui::style {

struct LengthContext {
    float viewport_width = 0.0f;
    float viewport_height = 0.0f;
    bool has_viewport = false;
    // What `em` means, and what a percentage is of where the property has a basis.
    float font_size = 16.0f;
    // The nearest query container's content box. Without one a `cq*` length is invalid; the block
    // axis needs a `size` container.
    float container_width = 0.0f;
    float container_height = 0.0f;
    bool has_container = false;
    bool has_container_height = false;
};

// Set by a resolution that read the context it names, whether it then succeeded or not.
struct LengthDependencies {
    bool viewport = false;
    bool container = false;
};

// px for `value` in `unit`; nullopt for a unit that is not a length or whose context is missing.
[[nodiscard]] std::optional<float> resolve_length_unit(Unit unit, float value,
                                                       const LengthContext& context,
                                                       LengthDependencies& used) noexcept;

// px for a compiled math function; nullopt when any operand is missing its context or the result
// is not finite, which makes the declaration behave as unset.
[[nodiscard]] std::optional<float> evaluate_length_math(const LengthMathValue& math,
                                                        const LengthContext& context,
                                                        LengthDependencies& used) noexcept;

} // namespace tessera::ui::style
