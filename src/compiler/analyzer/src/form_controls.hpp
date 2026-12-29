// SPDX-License-Identifier: MIT

// The front-end half of the value-shaped form tags (docs/specs/jsx-intrinsics-v1/html-aliases.md
// section 3.8, issues #1132/#1133): `<select>` and `input type="date"|"time"|"file"` lower onto the
// library adapters (`HtmlSelect`, ...), whose callbacks carry a string. This pass turns React's
// event shape into that one and folds the `<option>` children into list attributes, before the
// rules and the lowering run.
#pragma once

#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/module_ast.hpp"

namespace tessera::compiler::jsx::shim {

void rewrite_form_controls(Module& module, DiagnosticSink& sink);

} // namespace tessera::compiler::jsx::shim
