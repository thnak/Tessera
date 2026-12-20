// SPDX-License-Identifier: MIT

#pragma once

#include "genui_types.hpp"

#include <expected>
#include <memory>
#include <string_view>

namespace tessera::ui::style {
struct PreparedStyleSheet;
} // namespace tessera::ui::style

namespace tessera::genui_spike {

// Prepares a unit's run-time stylesheet with the existing stylesheet engine (ADR-140 section 3.4,
// ADR-141 section 4): the same `Preparer` the compiled tier uses, no second CSS engine. The
// profile gates the two things a unit may not reach outside its own subtree: an `@import` (the
// spike has no CSS import resolver, so it is refused under both profiles) and an external `url()`.
// Each refusal is one named diagnostic before the engine sees the text; a diagnostic the engine
// itself raises for a skipped `@import` is converted to the same code.
//
// `source` is capped by `limits.max_stylesheet_bytes` first, so the scan below is bounded.
[[nodiscard]] std::expected<std::shared_ptr<const ui::style::PreparedStyleSheet>, Diagnostic>
prepare_unit_stylesheet(std::string_view source, const SandboxLimits& limits, TrustProfile profile);

} // namespace tessera::genui_spike
