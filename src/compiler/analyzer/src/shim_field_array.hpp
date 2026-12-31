// SPDX-License-Identifier: MIT

// `<FieldArray name="x">{(x) => ...}</FieldArray>` (ADR-165). The render function is not a runtime
// closure: the body of `x.map(...)` becomes a row component, the rows are keys in a state of the
// owning component, and `x.append/remove/insert` become the reserved calls
// `tsrFieldArray.<method>("x", ...)` that lower to the `fieldArray` action.
#pragma once

#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/module_ast.hpp"

namespace tessera::compiler::jsx::shim {

// Runs before the `initial` object rewrite: it takes the array seeds out of `initial`.
void rewrite_field_arrays(Module& module, DiagnosticSink& sink);

} // namespace tessera::compiler::jsx::shim
