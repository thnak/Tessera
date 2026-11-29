// SPDX-License-Identifier: MIT

// The `useLocation` rewrite of the shim pass (docs/specs/router-shim-v1.md section 4), kept out of
// shim_expansion.cpp so each file stays one responsibility.
//
//   const { pathname, search } = useLocation();
//     ->  const tesseraRouterLocation = useService<RouterService>();
//         const pathname = useObservable(tesseraRouterLocation.pathname);
//         const search = useObservable(tesseraRouterLocation.search);
//
// The three members are scalar `Observable<std::string>` of `RouterService` (the built-in service
// lists them under `observables`), so the existing observable machinery gives the reactivity and
// no record type is invented.
#pragma once

#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/module_ast.hpp"

#include <string>

namespace tessera::compiler::jsx::shim {

// `local` is the name the `useLocation` import introduced (empty when not imported).
void rewrite_location(Module& module, DiagnosticSink& sink, const std::string& local);

// `const { id } = useParams();` -> `useObservable(router.param("id"))` per name (issue #1118).
// `local` is the name the `useParams` import introduced (empty when not imported).
void rewrite_params(Module& module, DiagnosticSink& sink, const std::string& local);

} // namespace tessera::compiler::jsx::shim
