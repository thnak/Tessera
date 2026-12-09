// SPDX-License-Identifier: MIT

// Component-scoped literal DOM queries (ADR-120 decision 5, docs/specs/dom-substitutes-v1.md
// section 3.1): `const title = document.querySelector(".title")`, `document.getElementById("hero")`
// and `ref.closest(".card")` with a string-literal selector are resolved by the compiler against
// the JSX the component writes, so they cost nothing at run time. The statement becomes `const
// title = useRef(null)` and the matched element gains `ref={title}`: from there it is an ordinary
// `useRef`, and the lowering and codegen need to know nothing about the query.
//
// The scope is the component. A node a caller passes as `{children}` belongs to the component that
// wrote the JSX, so it is found by the caller's queries and not the callee's. A dynamic selector
// string is not resolved here and stays `TESSERA_JSX_SUBSET_DOM` (the next pass reports it).
#pragma once

#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/module_ast.hpp"

namespace tessera::compiler::jsx::dom {

void resolve_literal_queries(Module& module, DiagnosticSink& sink);

} // namespace tessera::compiler::jsx::dom
