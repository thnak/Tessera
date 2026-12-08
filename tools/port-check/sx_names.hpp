// SPDX-License-Identifier: MIT
//
// The fixed vocabulary of MUI `sx` that `sx_classify.cpp` maps (ADR-112): shorthand keys, which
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

// `primary.main` -> `--color-primary-main`; nullopt when the string is not a MUI palette path.
[[nodiscard]] std::optional<std::string> palette_token(std::string_view path);

// The min-width of a MUI breakpoint key (xs 0, sm 600, md 900, lg 1200, xl 1536); nullopt
// otherwise.
[[nodiscard]] std::optional<int> breakpoint_min_width(std::string_view key);

} // namespace tessera::port_check
