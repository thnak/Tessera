// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/jsx/module_ast.hpp"
#include "tessera/compiler/rules/arrow_role.hpp"
#include "tessera/compiler/rules/behavior_info.hpp"
#include "tessera/compiler/rules/context_info.hpp"
#include "tessera/compiler/rules/effect_info.hpp"
#include "tessera/compiler/rules/environment_info.hpp"
#include "tessera/compiler/rules/mutation_info.hpp"
#include "tessera/compiler/rules/observable_info.hpp"
#include "tessera/compiler/rules/reducer_info.hpp"
#include "tessera/compiler/rules/resource_info.hpp"
#include "tessera/compiler/rules/service_info.hpp"
#include "tessera/compiler/rules/symbol.hpp"

#include <cstddef>
#include <string_view>
#include <vector>

namespace tessera::compiler::rules {

// The analysis of one component. Points into the Module it was built from, which must outlive it.
struct ComponentAnalysis {
    const jsx::ModuleItem* item = nullptr;
    std::size_t item_index = 0; // index into Module::items
    // The module's compile-time constants (`ModuleItem::constant` set), in source order.
    std::vector<const jsx::ModuleItem*> constants;
    // False when the parser marked the item invalid (nothing analysed) or analysis reported an
    // error. Lowering emits no IR for a component with ok == false.
    bool ok = true;
    std::vector<Symbol> symbols;         // declaration order: props first, then body statements
    std::vector<EffectInfo> effects;     // body order
    std::vector<BehaviorInfo> behaviors; // body order
    std::vector<EnvironmentInfo> environment; // body order
    std::vector<ArrowInfo> arrows;            // source order of first occurrence
    // ADR-066 item 4: `useReducer` statements in their accepted form, in body order. A rejected
    // one is a diagnostic and contributes no entry.
    std::vector<ReducerInfo> reducers;
    // ADR-066 item 5 (issue #802): `useContext` statements in their accepted form, in body order.
    // A rejected one is a diagnostic and contributes no entry. The contexts themselves are
    // module-scope, so they live on AnalyzedModule.
    std::vector<ContextUseInfo> context_uses;
    // ADR-050 section 3.1 (issue #177): `useService<T>()` statements in their accepted form, in
    // body order. A rejected one is a diagnostic and contributes no entry.
    std::vector<ServiceUseInfo> service_uses;
    // ADR-124: how many async handlers and chains (async slots) the component declares; the bound
    // is 8 (arrows.cpp reports the ninth).
    std::size_t async_slots = 0;
    // ADR-067 item 1 (issue #656): `useResource` calls in their accepted form, in body order. A
    // rejected one is a diagnostic and contributes no entry.
    std::vector<ResourceInfo> resources;
    // ADR-115 (issue #1525): `useMutation` calls in their accepted form, in body order. A call that
    // broke a rule is reported and not recorded.
    std::vector<MutationInfo> mutations;
    // ADR-050 open question 6: `useObservable(svc.member)` statements in their accepted form, in
    // body order. A rejected one is a diagnostic and contributes no entry.
    std::vector<ObservableInfo> observables;

    // First declaration of `name`, or null.
    [[nodiscard]] const Symbol* find(std::string_view name) const;
    // Role of `arrow`, or null when it is not an arrow of this component.
    [[nodiscard]] const ArrowInfo* find_arrow(const jsx::Expr* arrow) const;
};

} // namespace tessera::compiler::rules
