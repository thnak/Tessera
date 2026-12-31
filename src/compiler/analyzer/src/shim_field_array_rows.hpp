// SPDX-License-Identifier: MIT

// The rewrites inside one `<FieldArray>` render function (shim_field_array.hpp): the uses of the
// handle and the `Field` names of the row element.
#pragma once

#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/module_ast.hpp"

#include <set>
#include <string>
#include <vector>

namespace tessera::compiler::jsx::shim {

// One `<FieldArray>` being rewritten.
struct FieldArrayUse {
    std::string name;
    std::string handle;     // the render function's parameter
    std::string rows_state; // `tsrRows_<name>`
    std::string row_component;
    std::vector<std::string> columns; // the row's `Field`s, in order
    std::string item;                 // the `.map` item parameter
    std::string index;                // the row's index prop
    bool uses_length = false;         // the row reads `handle.length`
};

inline constexpr const char* kFieldArrayValueColumn = "value"; // `x.${index}`

// The element an arrow returns: an expression body, or a block that is one `return`. Null for any
// other shape.
[[nodiscard]] JsxPtr* returned_element(Expr& arrow);

// The `handle.map(...)` calls of the render body.
[[nodiscard]] std::vector<Expr*> find_row_maps(JsxNode& body, const std::string& handle);

// The row element: fills `use.columns`, renames the `Field`s after their column, turns the
// handle's uses into the row's props or the reserved calls and refuses reads of `outer` names.
void rewrite_row(JsxNode& element, FieldArrayUse& use, const std::set<std::string>& outer,
                 DiagnosticSink& sink);

// The rest of the render body: `map` becomes the list of row instances, `length` the rows state and
// the methods the reserved calls.
void rewrite_owner(JsxNode& body, FieldArrayUse& use, DiagnosticSink& sink);

} // namespace tessera::compiler::jsx::shim
