// SPDX-License-Identifier: MIT

// The `useOutlet` hook form of the react-router shim (docs/specs/router-shim-v1.md section 4.3,
// issue #1186): the value of the layout's nested-route slot, bound to a name.
//
//   const outlet = useOutlet();  ... <View>{outlet}</View>
//     ->  <View>{children}</View>
//
// The binding is erased and every read of it is the layout's `children` slot, exactly what
// `<Outlet />` lowers to, so the hook form adds no IR and no run-time cost.
#pragma once

#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/module_ast.hpp"

#include <string>

namespace tessera::compiler::jsx::shim {

// `use_local` is the local name of the `useOutlet` import, empty when not imported.
void rewrite_outlet_hook(Module& module, DiagnosticSink& sink, const std::string& use_local);

} // namespace tessera::compiler::jsx::shim
