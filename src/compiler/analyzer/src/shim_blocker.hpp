// SPDX-License-Identifier: MIT

// The `useBlocker` rewrite of the shim pass (docs/specs/router-shim-v1.md section 4.4, ADR-105,
// issue #1528).
//
//   const blocker = useBlocker(dirty);
//   ... blocker.state === "blocked" ... blocker.proceed() ... blocker.reset() ...
//     ->  const tesseraRouterBlocker = useService<RouterService>();
//         const tesseraBlockerState_blocker = useObservable(tesseraRouterBlocker.block_state);
//         useEffect(() => { tesseraRouterBlocker.block(dirty); return () => { ...block(false); };
//         }, [dirty]);
//         ... tesseraBlockerState_blocker === "blocked" ... tesseraRouterBlocker.proceed() ...
//           tesseraRouterBlocker.reset_block() ...
#pragma once

#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/module_ast.hpp"

#include <string>

namespace tessera::compiler::jsx::shim {

// `local` is the name the `useBlocker` import introduced (empty when not imported).
void rewrite_blocker(Module& module, DiagnosticSink& sink, const std::string& local);

} // namespace tessera::compiler::jsx::shim
