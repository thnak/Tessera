// SPDX-License-Identifier: MIT

// The `t(...)` call rewrite of the i18n shim (docs/specs/store-i18n-shims-v1.md section 4.3,
// ADR-106): key forms (literal, `ns:key`, a prop typed as a union of literals), the `ns` and
// `defaultValue` options, the checks against the catalog and the `tesseraMessage` result, kept
// apart from shim_i18n.cpp so each file stays one responsibility.
#pragma once

#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/module_ast.hpp"

#include <map>
#include <set>
#include <string>

namespace tessera::compiler::jsx::shim {

inline constexpr std::string_view kI18nEpochName = "i18nLocaleEpoch";

// What one component's `t` calls are rewritten against.
struct TContext {
    const Module& module;
    const ModuleItem& component;
    DiagnosticSink& sink;
    const std::set<std::string>* catalog; // the default locale's key set; null: unchecked
    std::set<std::string>* used;          // receives every catalog id a call reads; may be null
    const std::string& default_ns;        // the `useTranslation(ns)` namespace; empty: none
    std::map<std::string, std::string>* defaulted = nullptr; // id -> default of an uncatalogued key
};

// Rewrites `call` (a `t(...)` call) in place into the `tesseraMessage` call, or a conditional chain
// of them for a typed key, or the default text of a key the catalog lacks. False, with a
// diagnostic, when the call has no form; `call` is then unchanged enough to be dropped.
[[nodiscard]] bool lower_t_call(const TContext& context, Expr& call, bool in_arrow);

} // namespace tessera::compiler::jsx::shim
