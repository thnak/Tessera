// SPDX-License-Identifier: MIT
//
// The fixed vocabulary of MUI `sx` that `sx_classify.cpp` maps (ADR-113): shorthand keys, which
// properties take the 8px spacing unit or a fraction-as-percent, and the breakpoints.

#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::port_check {

// The CSS properties a key names: `px` -> padding-left and padding-right, `bgcolor` ->
// background-color, `marginTop` -> margin-top.
[[nodiscard]] std::vector<std::string> sx_properties(std::string_view key);

[[nodiscard]] std::string kebab_case(std::string_view camel);

// margin, padding and gap take a number as multiples of the 8px spacing unit.
[[nodiscard]] bool is_spacing_property(std::string_view css_property);
// width, height and the min/max forms take a number at most 1 as a fraction (percent).
[[nodiscard]] bool is_sizing_property(std::string_view css_property);
// Properties whose bare number stays unitless.
[[nodiscard]] bool is_unitless_property(std::string_view css_property);
[[nodiscard]] bool is_color_property(std::string_view css_property);

// `primary.main` -> `--accent`, `text.secondary` -> `--on-surface-muted` (the tokens the bundled
// themes define, ADR-064); any other palette path is the mechanical `--color-<group>-<shade>`
// (`grey.100` -> `--color-grey-100`) for the project theme to define. nullopt when the string is
// not a MUI palette path.
[[nodiscard]] std::optional<std::string> palette_token(std::string_view path);

// True for a token the bundled themes define, so a port needs to add nothing for it.
[[nodiscard]] bool is_builtin_token(std::string_view token);

// The min-width of a MUI breakpoint key (xs 0, sm 600, md 900, lg 1200, xl 1536); nullopt
// otherwise.
[[nodiscard]] std::optional<int> breakpoint_min_width(std::string_view key);

} // namespace tessera::port_check
