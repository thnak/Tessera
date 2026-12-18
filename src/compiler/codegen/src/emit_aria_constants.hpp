// SPDX-License-Identifier: MIT

#pragma once

#include <string>
#include <string_view>

// Generated-code spellings for the closed ARIA vocabulary (ADR-086 slices 86d/86e). Codegen links
// only the IR, so the key and role tables are repeated here and a unit test pins them against the
// engine's `AriaKey`/`AriaRole` tables; emitting a constant keeps the generated call off the
// runtime name lookup and string path.
namespace tessera::compiler::codegen::internal {

// `tessera::ui::AriaKey::<Enumerator>` for a known `aria-*` key, or empty for a custom name.
[[nodiscard]] std::string aria_key_expression(std::string_view name);

// The C++ argument for `set_aria`/`remove_aria`: the key constant when known, else the quoted
// attribute name (the string path for a custom `aria-*`).
[[nodiscard]] std::string aria_key_argument(std::string_view name);

// `tessera::ui::AriaRole::<Enumerator>` when `name` is the exact canonical spelling, else empty
// (an alias or unknown role keeps its authored text, so the emitter uses a symbol or string).
[[nodiscard]] std::string aria_role_expression(std::string_view name);

// True when a literal role is emitted as `kSymbol<"name">` and must be collected into the
// component's static symbol table (any non-empty role within the static name byte cap).
[[nodiscard]] bool aria_role_uses_static_symbol(std::string_view name);

// The C++ argument for a literal `set_role`: the role enum constant for a canonical spelling,
// `tessera::ui::style::kSymbol<"...">` for any other bounded role text (installed with the
// component's static names), else the quoted text.
[[nodiscard]] std::string aria_role_argument(std::string_view name);

} // namespace tessera::compiler::codegen::internal
