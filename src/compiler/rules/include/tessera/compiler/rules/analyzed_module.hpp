// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/rules/component_analysis.hpp"
#include "tessera/compiler/services/manifest_types.hpp"

#include <deque>
#include <vector>

namespace tessera::compiler::rules {

// Result of analyze_module: one ComponentAnalysis per component item, in source order, and every
// diagnostic in report order (component order, then statement order within a component).
struct AnalyzedModule {
    std::vector<ComponentAnalysis> components;
    // ADR-066 item 5 (issue #802): the module-scope `createContext` consts, in source order. A
    // rejected one is a diagnostic and contributes no entry. Contexts are module facts, not
    // component facts: the provider tree walk and every consumer read them.
    std::vector<ContextInfo> contexts;
    // The service interfaces of the module's zustand-shim stores (store_service.hpp), one per
    // `Module::stores` entry. A deque so the `ServiceUseInfo::decl` pointers into it survive the
    // move of this result.
    std::deque<services::ManifestService> store_services;
    std::vector<jsx::Diagnostic> diagnostics;
    // ADR-140 section 1 (#1796): dynamic features the analysis recognised (a checked cast whose
    // target names a declared type), for the lowerer to merge into the IR `dynamicFeatures`.
    std::vector<std::string> dynamic_features;

    [[nodiscard]] bool has_errors() const;
    // Analysis of the component at Module::items[item_index], or null for other items.
    [[nodiscard]] const ComponentAnalysis* find_component(std::size_t item_index) const;
    // The context const `name` declares, or null.
    [[nodiscard]] const ContextInfo* find_context(std::string_view name) const;
};

} // namespace tessera::compiler::rules
