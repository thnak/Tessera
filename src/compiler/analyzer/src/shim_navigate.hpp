// SPDX-License-Identifier: MIT

// The `<Navigate>` rewrite of the shim pass (docs/specs/router-shim-v1.md section 4.6, ADR-105,
// issue #1529): navigate on mount.
//
//   {!user && <Navigate to="/login" replace />}
//     ->  {!user && <TesseraNavigateReplace to="/login" />}
//
// with one synthesized component per spelling used:
//
//   function TesseraNavigateReplace({ to }: { to: string }) {
//     const router = useService<RouterService>();
//     useEffect(() => { router.replace(to); }, [to]);
//     return <View style={{ display: "none" }} />;
//   }
//
// so the effect runs when the element mounts (and when `to` changes), which is what react-router's
// element does, and a conditional around it decides whether it mounts.
#pragma once

#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/module_ast.hpp"

#include <string>

namespace tessera::compiler::jsx::shim {

// `local` is the name the `Navigate` import introduced (empty when not imported).
void rewrite_navigate_elements(Module& module, DiagnosticSink& sink, const std::string& local);

} // namespace tessera::compiler::jsx::shim
