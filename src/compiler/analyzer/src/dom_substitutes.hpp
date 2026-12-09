// SPDX-License-Identifier: MIT

// DOM and browser API substitutes (ADR-110, docs/specs/dom-substitutes-v1.md). Two front-end
// passes that run before the shim and custom-hook passes:
//
//   * `reject_dom_access` reports a read of a browser global (`document`, `window`,
//     `localStorage`, ...) or a DOM method (`querySelector`, `addEventListener`, ...) as
//     `TESSERA_JSX_SUBSET_DOM`, with a hint that names the typed replacement;
//   * `rewrite_shortcuts` turns `useShortcut(keys, fn)` into the `useHotkeys` behavior hook call,
//     and `useDocumentTitle(title)` into the options-object form of the manifest entry.
//
// Neither adds an IR kind: a rewritten module is ordinary subset code.
#pragma once

#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/module_ast.hpp"

#include <string_view>

namespace tessera::compiler::jsx::dom {

// What a rejected DOM name maps to. `planned` marks a replacement whose lowering has not landed:
// the hint then says so instead of naming a hook the front end would refuse.
struct Substitute {
    std::string_view replacement;
    bool planned = false;
};

// The substitute for a browser global (`document`, `localStorage`, ...), or null when `name` is
// not one. `member` is the property read from it ("" for a bare use) and refines the answer.
[[nodiscard]] const Substitute* global_substitute(std::string_view name,
                                                  std::string_view member) noexcept;

// The substitute for a DOM method or property read on any receiver (`.querySelector`,
// `.innerHTML`, ...), or null.
[[nodiscard]] const Substitute* member_substitute(std::string_view member) noexcept;

void reject_dom_access(Module& module, DiagnosticSink& sink);

void rewrite_shortcuts(Module& module, DiagnosticSink& sink);

// `const [v, setV] = useStorage("key", "default")` and `useStorageJson("key", default)` become the
// `useState` they persist, with the key recorded on the statement (`Statement::persist_key`) for
// the lowering (ADR-110, docs/specs/dom-substitutes-v1.md section 10).
void rewrite_storage(Module& module, DiagnosticSink& sink);

} // namespace tessera::compiler::jsx::dom
