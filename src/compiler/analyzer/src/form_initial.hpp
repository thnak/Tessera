// SPDX-License-Identifier: MIT

// `<Form initial={{ email: "", age: 1 }}>` (ADR-165 decision 1): the object literal becomes the
// `name=value` seed list the `Form` component declares, so lowering, codegen and the preview see
// one shape. The values are literals; an array value is a field array, which is not built yet.
#pragma once

#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/module_ast.hpp"

namespace tessera::compiler::jsx::shim {

void rewrite_form_initial(Module& module, DiagnosticSink& sink);

} // namespace tessera::compiler::jsx::shim
