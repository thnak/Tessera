// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/module_ast.hpp"

#include <string_view>

// The zustand `create` half of the shim pass (docs/specs/store-i18n-shims-v1.md section 3, issue
// #1045). Not installed; only shim_expansion.cpp includes it.
namespace tessera::compiler::jsx::shim {

// Moves every module-level `const useX = create<T>()(...)` out of `module.items` into
// `module.stores` after validating its form (`TESSERA_SHIM_FORM`). `create_local` is the local
// name `create` was imported under.
void extract_stores(Module& module, std::string_view create_local, DiagnosticSink& sink);

// Rewrites the hook calls of every component (and rejects them in custom hooks):
//
//   const count = useCart((s) => s.count);   ->   const store_cart = useService<CartStore>();
//                                                 const store_cart_state =
//                                                 useObservable(store_cart.state); const count =
//                                                 store_cart_state.count;
//   const add = useCart((s) => s.add);       ->   (dropped; add(2) is store_cart.add(2))
void rewrite_store_hooks(Module& module, DiagnosticSink& sink);

} // namespace tessera::compiler::jsx::shim
