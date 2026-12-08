// SPDX-License-Identifier: MIT

// `useAsyncEffect` (ADR-104 decision 2, issue #1524). The parser accepts `async () => { ... }` only
// as its first argument and `await` only inside that body. This pass then turns the call into the
// `useEffect` whose arrow is marked `is_async`, so the rules, the lowering and the dependency check
// see one effect form and the async flag. It adds no IR kind of its own.
#pragma once

#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/module_ast.hpp"

namespace tessera::compiler::jsx::async_effect {

// Renames each `useAsyncEffect(async () => {...}, [deps])` statement to `useEffect` (reporting
// `TESSERA_REACT_HOOK_ARG` for a call that is not that form) and rewrites the import binding the
// same way, dropping it when the module already imports `useEffect`.
void rewrite_async_effects(Module& module, DiagnosticSink& sink);

} // namespace tessera::compiler::jsx::async_effect
