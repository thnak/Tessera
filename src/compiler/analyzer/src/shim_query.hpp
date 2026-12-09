// SPDX-License-Identifier: MIT

// `useQuery` over a typed service method (ADR-075 section 3, ADR-108, issue #1525): the read side
// of the query layer as a compile-time rewrite onto `useResource`, which already binds a service
// method and a key to the data store (pending-ui-v1.md section 3). No new IR and no runtime.
//
//   const q = useQuery({ queryKey: ["items", tenant, id], queryFn: () => api.load(id) });
//
// becomes `const q = useResource(api.load, id);` and the reads `q.isPending`, `q.isFetching` and
// `q.isError` become comparisons of `q.status` / `q.error`; `q.data`, `q.error` and `q.status` are
// the resource's own. `queryKey` is checked (a literal type name, then a scope the key must carry,
// ADR-075 section 3) and then dropped: the resource's identity is the method and its arguments.
#pragma once

#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/module_ast.hpp"

namespace tessera::compiler::jsx::shim {

// Rewrites each `useQuery` statement of a component (reporting `TESSERA_SHIM_FORM` for one outside
// the accepted form and `TESSERA_SHIM_UNSUPPORTED` for an option or member of the coverage table
// that is not built). A module with its own `useQuery` hook keeps it.
void rewrite_query_hooks(Module& module, DiagnosticSink& sink);

} // namespace tessera::compiler::jsx::shim
