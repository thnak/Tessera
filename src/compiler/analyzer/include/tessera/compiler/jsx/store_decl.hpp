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

// One state field of the initializer: `count: 0`. `initial` is a literal (or a literal object or
// array), the value the generated service constructs its observable with.
struct StoreField {
    std::string name;
    Span span;
    ExprPtr initial;
};

// One function field: `add: (n: int) => set((s) => ({ count: s.count + n }))`. `body` is the
// validated arrow, kept for the C++ generation of the store service; `param_types` are the written
// annotations (a plain type name each).
struct StoreAction {
    std::string name;
    Span span;
    std::vector<std::string> params;
    std::vector<std::string> param_types;
    ExprPtr body;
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

} // namespace tessera::compiler::jsx
