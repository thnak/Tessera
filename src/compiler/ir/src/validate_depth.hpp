// SPDX-License-Identifier: MIT
//
// The shared state of the IR bounds pre-pass: one measured violation, reported before any
// recursive walk so a walk that overflows on its input cannot be the thing that reports it.
// `validate.cpp` owns the single-tree and expression measurements; `validate_depth.cpp` owns
// the composed (through component references) measurement. Both write into an
// `IrBoundViolation`.

#pragma once

#include "tessera/compiler/ir/module.hpp"

#include <cstddef>
#include <string>

namespace tessera::compiler::ir {

// The bounds from docs/design/security.md section 3.2. Depth 128 matches the front end's
// TESSERA_JSX_LIMIT_DEPTH so an IR tree cannot be deeper than the parser would have accepted, and
// 200000 matches its token cap for the same reason: the validator must not be the first stage to
// accept a shape the front end would have refused.
inline constexpr int kMaxIrDepth = 128;
inline constexpr std::size_t kMaxIrNodes = 200000;

// One measured violation, reported before the recursive walk so the walk never runs on a tree that
// would overflow it.
struct IrBoundViolation {
    bool hit = false;
    const char* code = "";
    std::string detail;
    SourceSpan where;
};

// Folds one component's composed depth (its own tree plus, at the deepest `Component` reference
// inside it, that component's composed depth, recursively) into `out`, reporting the first
// component whose composition crosses `kMaxIrDepth` with the same code the single-tree check
// uses. Computed iteratively in topological order (see validate_depth.cpp).
void measure_composed_depth(const IrModule& module, IrBoundViolation& out);

} // namespace tessera::compiler::ir
