// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/jsx/module_ast.hpp"

#include <optional>
#include <string>

namespace tessera::genui_spike {

// A network request has to be explicit (docs/specs/jsx-subset-v1-jsx.md section 12.2, ADR-075): a
// `fetch(...)` is only meaningful as the receiver of a `.then`/`.catch`/`.finally` chain or as the
// operand of an `await` in a `useAsyncEffect`. A call whose result is never consumed (a bare
// statement, an argument, a JSX child, a local nothing reads with a chain or an `await`) would be
// dropped without a trace by the lowering, so the sandbox reports it. The text starts with the
// existing front-end code the case falls under, TESSERA_JSX_SUBSET_CALL (an arbitrary call); no new
// catalog entry is needed. Null when every network call is consumed.
[[nodiscard]] std::optional<std::string>
unconsumed_network_call(const compiler::jsx::Module& module);

} // namespace tessera::genui_spike
