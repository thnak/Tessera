// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/properties/property_registry.hpp"

#include <string_view>
#include <vector>

// Value rules the property registry delegates so that file stays under the source-size limit:
// the `background` shorthand and the `window-backdrop` keyword set.
namespace tessera::ui::style {

// `background: <image> || <position> [ / <size> ]? || <repeat-style> || <color>` (issue #457,
// issue #1883 slice 5). The colour goes to `background-color`, the gradient to `background-image`
// and the per-layer geometry to `background-position`, `background-size` and `background-repeat`;
// origin/clip/attachment keywords, `url()`, and any other layer component are reported as an
// unsupported value and the declaration is ignored whole, never half applied. Every longhand is
// emitted so an unnamed component resets to its initial value.
[[nodiscard]] PropertyExpansionResult expand_background_shorthand(const Declaration& declaration);

// Splits one layer at whitespace outside parentheses (a whole `linear-gradient()` stays one
// component). Shared with the `mask` shorthand.
[[nodiscard]] std::vector<std::string_view> split_layer_components(std::string_view text);

// True when `text` is one keyword of the `window-backdrop` grammar (glass-v1.md section 2).
// `auto` is a valid request even though it is never a resolved material.
[[nodiscard]] bool is_window_backdrop_value(std::string_view text);

} // namespace tessera::ui::style
