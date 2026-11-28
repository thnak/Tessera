// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/ir/action.hpp"
#include "tessera/compiler/ir/expr.hpp"
#include "tessera/compiler/ir/source_span.hpp"

#include <string>
#include <vector>

namespace tessera::compiler::ir {

// One `set(partial)` of a store action (docs/specs/ir-v1.md section 2.3, issue #1102): the written
// members of the partial in source order, each value a pure expression. A value reads the current
// state as `state` / `state.<member>` and the action's parameters by name; both are action locals,
// like a handler parameter.
struct StoreSet {
    std::vector<RecordField> fields;
};

// One action of a store: a void method of the generated service that applies its sets in order,
// each against the state the previous one left.
struct StoreAction {
    std::string name;
    std::vector<Param> params;
    std::vector<StoreSet> sets;
};

// A zustand-shim store (docs/specs/store-i18n-shims-v1.md): the service `tessera.store.<name>` with
// one `Observable<state_type>` called `state`. `initial` is the `record` expression the observable
// is seeded with, which the evaluator reads for the Studio preview.
struct Store {
    std::string id;         // `tessera.store.CartStore`, the registry id of the service
    std::string name;       // `CartStore`
    std::string state_type; // the declared record `Cart`
    ExprPtr initial;
    std::vector<StoreAction> actions;
    SourceSpan source;
};

} // namespace tessera::compiler::ir
