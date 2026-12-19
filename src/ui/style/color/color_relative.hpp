// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/color_value.hpp"
#include "tessera/ui/style/color/color.hpp"

#include <optional>
#include <string_view>
#include <utility>

// CSS Color 5 relative colour syntax (section 2): `oklch(from <color> l c h)` and kin, for the
// `lab()`/`lch()`/`oklab()`/`oklch()`/`hwb()`/`color()` functions `color_spaces.cpp` parses.
// Split out because the channel-expression evaluator is a second responsibility beside the
// absolute space grammars. Internal to the style library.
namespace tessera::ui::style::detail {

// Whether `text` at `pos` starts the relative marker: the word `from` on its own. Shared with
// `color_spaces.cpp`, which routes a `from ...` call here before the absolute grammar.
[[nodiscard]] bool starts_relative_origin(std::string_view text, std::size_t pos);

// Evaluates one relative call: `args_body` is everything between the function's parentheses
// before the top-level `/`, `alpha_body` the (already trimmed) alpha slot or empty. The origin
// colour is resolved in the function's own space; the channel expressions (keywords, numbers,
// percentages, `none`, plain arithmetic and `calc()`) are substituted and run through the
// absolute grammar's conversions. Nullopt for any malformed form.
[[nodiscard]] std::optional<ColorRgba> relative_color(std::string_view function,
                                                      std::string_view args_body,
                                                      std::string_view alpha_body,
                                                      const ColorContext& context, int depth);

// The origin colour after `from` in a relative call: the colour text and the byte count from
// the end of `args` back to the first channel (so the channels are `args[size - second..]`).
[[nodiscard]] std::optional<std::pair<std::string_view, std::size_t>>
relative_origin(std::string_view args, const ColorContext& context, int depth);

} // namespace tessera::ui::style::detail
