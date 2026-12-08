// SPDX-License-Identifier: MIT

// The `useSearchParams` rewrite of the shim pass (docs/specs/router-shim-v1.md section 4.5,
// ADR-105, issue #1529).
//
//   const [searchParams, setSearchParams] = useSearchParams();
//   searchParams.get("page")          ->  tesseraQuery_page
//   setSearchParams({ page: next })   ->  tesseraRouterQuery.set_query("page", next)
//
// with `const tesseraQuery_page = useObservable(tesseraRouterQuery.query("page"));` hoisted to the
// binding's place, one per distinct literal key.
#pragma once

#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/module_ast.hpp"

#include <string>

namespace tessera::compiler::jsx::shim {

// `local` is the name the `useSearchParams` import introduced (empty when not imported).
void rewrite_search_params(Module& module, DiagnosticSink& sink, const std::string& local);

} // namespace tessera::compiler::jsx::shim
