// SPDX-License-Identifier: MIT

// `useOutletContext` and `<Outlet context={v} />` of the react-router shim
// (docs/design/router-shim.md decision 11, issue #1170): one synthesized module-scope static
// context per value type `T`.
//
//   const ctx: Row = { id: id };  <Outlet context={ctx} />
//     ->  <OutletContext_Row.Provider value={ctx}>{children}</OutletContext_Row.Provider>
//   const row = useOutletContext<Row>();
//     ->  const row = useContext(OutletContext_Row);
//   (module scope)  const OutletContext_Row = createContext<Row>({ id: "" });
//
// The rewritten module is ordinary ADR-066 item 5 subset code, so the context rules, lowering and
// the provider push check and emit it with no shim-specific path.
#pragma once

#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/module_ast.hpp"

#include <set>
#include <string>

namespace tessera::compiler::jsx::shim {

// The synthesized context's const name for value type `type`.
[[nodiscard]] std::string outlet_context_name(const std::string& type);

// `<Outlet context={ctx} />` of `layout` -> the provider wrapped around `{children}`. `ctx` must
// name a `const ctx: T = ...;` of the layout body, which is where T comes from (a JSX attribute
// has no type). Returns false after reporting; on success the canonical `T` joins `types` — an
// imported alias canonicalizes to the declaring record's name (issue #1187 item 1), so the
// provider and a cross-file reader name one context.
bool wrap_outlet_context(JsxNode& outlet, const Module& module, const ModuleItem& layout,
                         DiagnosticSink& sink, std::set<std::string>& types);

// `const x = useOutletContext<T>();` in a component body -> `useContext` of the T context.
void rewrite_outlet_reads(Module& module, DiagnosticSink& sink, const std::string& use_local,
                          std::set<std::string>& types);

// Appends one `const OutletContext_T = createContext<T>(zero value of T);` per type in `types`.
void synthesize_outlet_contexts(Module& module, DiagnosticSink& sink,
                                const std::set<std::string>& types);

} // namespace tessera::compiler::jsx::shim
