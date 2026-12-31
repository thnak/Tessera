// SPDX-License-Identifier: MIT

// The submit handler of a Form with field arrays reads `data.<array>` (ADR-165 decision 6).
#pragma once

#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/module_ast.hpp"

#include <string>
#include <vector>

namespace tessera::compiler::jsx::shim {

// One rewritten `<FieldArray>` of a component and the Form around it.
struct FieldArrayData {
    JsxNode* form = nullptr;
    JsxNode* array = nullptr;
    std::string name;
    std::vector<std::string> columns;
};

// Rewrites each such Form's `onSubmit={(data) => ...}`: `data.<array>` becomes state the generated
// binding fills with the rows' values just before the call. A single `value` column reads as a
// list of strings, anything else as a list of records, whose type is appended to `types`; the new
// state declarations go to `states`.
void rewrite_submit_data(ModuleItem& owner, const std::vector<FieldArrayData>& arrays,
                         std::vector<ModuleItem>& types, std::vector<Statement>& states,
                         DiagnosticSink& sink);

} // namespace tessera::compiler::jsx::shim
