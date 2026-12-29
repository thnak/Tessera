// SPDX-License-Identifier: MIT

#pragma once

#include <optional>
#include <string>
#include <string_view>

// Constant folding of math functions inside a declaration value, so every value parser (lengths,
// shadows, translate, line-height) reads the literal. Generated utility CSS writes its whole scale
// as `calc(var(--spacing) * 4)`, which after substitution is a constant.
namespace tessera::ui::style::detail {

// `text` with every `calc()`/`min()`/`max()`/`clamp()` whose operands are all one of px/rem,
// numbers or percentages replaced by its value (`calc(0.25rem * 4)` -> `16px`). A function that
// needs layout context (`calc(100% - 8px)`, `em`, `vh`, `var()`) is kept as written. nullopt when
// nothing was replaced.
[[nodiscard]] std::optional<std::string> fold_constant_math(std::string_view text);

} // namespace tessera::ui::style::detail
