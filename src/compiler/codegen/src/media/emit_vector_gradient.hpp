// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "tessera/compiler/svg_gradient.hpp"

#include <optional>
#include <string>
#include <string_view>

// Gradient paint-server props of a `Path` (issue #1159): `fillGradient` / `strokeGradient` carry
// the canonical `svg_gradient` descriptor the `<svg>` rewrite emits. Codegen validates the
// literal and synthesizes the matching `<defs>` gradient in the Path's embedded SVG document.
namespace tessera::compiler::codegen::internal {

// Reads one gradient prop: absent leaves `out` empty; present must be a literal descriptor that
// parses cleanly, else false with a TESSERA_CODEGEN_UNSUPPORTED `error` naming the prop.
[[nodiscard]] bool read_gradient_prop(const ir::Node& node, const char* prop,
                                      std::optional<svg_gradient::Gradient>& out,
                                      std::string& error);

// One `<linearGradient>`/`<radialGradient>` element (without surrounding `<defs>`) with `id` and
// its stop children. Deterministic fixed attribute order; numbers are shortest round-trip text.
[[nodiscard]] std::string gradient_markup(std::string_view id,
                                          const svg_gradient::Gradient& gradient);

} // namespace tessera::compiler::codegen::internal
