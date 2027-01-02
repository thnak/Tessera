// SPDX-License-Identifier: MIT

#pragma once

#include "expression_lowering_internal.hpp"

#include <optional>
#include <string_view>

// ADR-140 section 3.3 (#1798): the interpreter standard-library call lowering (not installed).
namespace tessera::compiler::lowering::internal {

// True for a canonical standard-library call name (the new interpreted-tier set added by #1798;
// existing common pure calls are deliberately not listed, so `dynamicFeatures` only grows for the
// new surface).
[[nodiscard]] bool is_stdlib_call_name(std::string_view name) noexcept;

// `Math.*`, `Number.*`, `String.*`, `Array.*`, `Object.*`, `JSON.*`, `Date.*`, `Intl.*`, the bare
// standard-library calls and the new instance methods, in the interpreted tier only. Nullopt when
// the call is not one of these (the ordinary call rules continue).
[[nodiscard]] std::optional<ir::ExprPtr>
lower_stdlib_call(LoweringState& state, const jsx::Expr& expr, const jsx::Expr& callee);

// `Math.*`, `Number.*`, `String.*`, `Array.*`, `Object.*`, `JSON.*`, `Date.*` and `Intl.*` static
// calls (stdlib_lowering.cpp); nullopt when the receiver namespace is not one of these. An engaged
// null pointer reports an error.
[[nodiscard]] std::optional<ir::ExprPtr> lower_namespace_static(LoweringState& state,
                                                                const jsx::Expr& call,
                                                                const std::string& ns,
                                                                const std::string& method);

// `Math.abs`/`floor`/`ceil`/`round` as the pure functions, in both tiers; nullopt for another name,
// an engaged null pointer reports an error.
[[nodiscard]] std::optional<ir::ExprPtr>
lower_math_rounding(LoweringState& state, const jsx::Expr& call, const std::string& method);

// An object literal in the interpreted tier, lowered to `objectOf` / `objectMerge`.
[[nodiscard]] ir::ExprPtr lower_stdlib_object(LoweringState& state, const jsx::Expr& object);

} // namespace tessera::compiler::lowering::internal
