// SPDX-License-Identifier: MIT

#pragma once

#include <string_view>

namespace tessera::ui::style {

// The `mix-blend-mode` grammar (Compositing and Blending 1 section 5), shared by the declaration
// validator, `@supports` and the paint pass so the three can never disagree about which keywords
// exist. `normal` is the initial value and the only mode that does not isolate its element: every
// other keyword makes the element's group blend with the backdrop instead of compositing over it
// (paint_pass.cpp). The ids are declaration order, not CSS order.
enum class BlendMode : unsigned char {
    Normal,
    Multiply,
    Screen,
    Overlay,
    Darken,
    Lighten,
    ColorDodge,
    ColorBurn,
    HardLight,
    SoftLight,
    Difference,
    Exclusion,
    Plus,
    Hue,
    Saturation,
    Color,
    Luminosity,
};

// The CSS keyword for `mode`; "normal" for any out-of-range value a hand-built style could hold.
[[nodiscard]] const char* blend_mode_keyword(BlendMode mode) noexcept;

// Parses one `mix-blend-mode` keyword (any case, surrounding whitespace allowed). Returns `Normal`
// for `normal`, a missing/empty/`inherit`-family value and any keyword outside the grammar, so a
// hand-built style that never went through validation reads as the initial value instead of
// blending by accident.
[[nodiscard]] BlendMode parse_blend_mode(std::string_view value) noexcept;

// True when `value` (any case, trimmed) is exactly one `mix-blend-mode` keyword.
[[nodiscard]] bool is_supported_blend_mode(std::string_view value) noexcept;

} // namespace tessera::ui::style
