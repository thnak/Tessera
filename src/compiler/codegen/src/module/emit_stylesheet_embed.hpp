// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

#include <span>
#include <string>
#include <string_view>

namespace tessera::compiler::codegen::internal {

// The C++ identifier suffix of a `StylesheetRef::id` (`css::ui/app` -> `css_ui_app`): every run of
// non-alphanumeric characters becomes one `_` (emit_stylesheet_embed.cpp).
[[nodiscard]] std::string stylesheet_identifier(std::string_view id);

// Emits `<module.name>_stylesheets.hpp` (docs/specs/compiled-stylesheet-v1.md section 9): one
// `inline constexpr` array per resolved sheet, then the `kEmbeddedStylesheets` table of the
// engine's `tessera::ui::style::EmbeddedStylesheet` records, in `sheets` order. Deterministic: same
// sheets, same bytes.
[[nodiscard]] std::string emit_stylesheet_header(std::string_view module_name,
                                                 std::span<const ResolvedStylesheet> sheets);

// Emits `<module.name>_style_tables.hpp` (ADR-120): each sheet's constexpr tables in the namespace
// `style_tables_<id>` and the `kStaticStylesheets` table of `tessera::ui::style::StaticStylesheet`.
[[nodiscard]] std::string emit_style_tables_header(std::string_view module_name,
                                                   std::span<const ResolvedStylesheet> sheets);

} // namespace tessera::compiler::codegen::internal
