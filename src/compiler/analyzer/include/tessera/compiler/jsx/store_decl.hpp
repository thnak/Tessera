// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/jsx/ast.hpp"
#include "tessera/compiler/jsx/type_ast.hpp"

#include <string>
#include <string_view>
#include <vector>

// A module-level `create` call of the zustand shim, after the shim pass validated it
// (docs/specs/store-i18n-shims-v1.md section 3, issue #1045). The declaration is removed from the
// module's items and recorded here; the rules derive the generated store service from it
// (docs/design/store-i18n-shims.md).
namespace tessera::compiler::jsx {

// One state field of the initializer: `count: 0`. Its literal (or literal object or array) value is
// a property of `StoreDecl::initial`.
struct StoreField {
    std::string name;
    Span span;
};

// One function field: `add: (n: int) => set((s) => ({ count: s.count + n }))`. `body` is the
// validated arrow, kept for the C++ generation of the store service; `param_types` are the written
// annotations (a plain type name each).
// One `set(partial)` of an action body, in source order. `partial` is the object literal (it points
// into the action's `body`, whose heap nodes do not move with the declaration); every `get()` call
// in it was rewritten to the identifier `kStoreStateName`, so a value that reads the current state
// is a plain name chain (`s.count`, `$state.count`) for the lowering.
struct StoreSet {
    std::string state_name; // the `s` of `set((s) => ({ ... }))`; empty for `set({ ... })`
    const Expr* partial = nullptr;
};

inline constexpr std::string_view kStoreStateName = "$state";

struct StoreAction {
    std::string name;
    Span span;
    std::vector<std::string> params;
    std::vector<std::string> param_types;
    ExprPtr body;
    std::vector<StoreSet> sets;
};

struct StoreDecl {
    std::string hook;       // `useCart`, the const the author bound the `create` result to
    std::string name;       // `CartStore`, the TSX type name of the generated service
    std::string state_type; // `Cart`, the record type argument of `create<Cart>()`
    Span span;
    std::string set_name = "set";
    std::string get_name = "get";
    std::vector<StoreField> fields;
    std::vector<StoreAction> actions;
    // The object literal of the fields' initial values, in source order: what the generated service
    // constructs its observable with. The property values moved here from the written fields.
    ExprPtr initial;

    [[nodiscard]] const StoreField* find_field(std::string_view field) const noexcept {
        for (const StoreField& candidate : fields) {
            if (candidate.name == field) {
                return &candidate;
            }
        }
        return nullptr;
    }
    [[nodiscard]] const StoreAction* find_action(std::string_view action) const noexcept {
        for (const StoreAction& candidate : actions) {
            if (candidate.name == action) {
                return &candidate;
            }
        }
        return nullptr;
    }
};

// A store declared in another file of the project and imported here (issue #1113): a non-owning
// view of the declaring module's `StoreDecl` under the local name the import binds. The declaring
// module must outlive this one's analysis; `import_stores` (shim_expansion.hpp) fills it.
struct ImportedStore {
    const StoreDecl* decl = nullptr;
    std::string hook; // the local name of the import (`import { useCart as useBag }` -> `useBag`)
};

} // namespace tessera::compiler::jsx
