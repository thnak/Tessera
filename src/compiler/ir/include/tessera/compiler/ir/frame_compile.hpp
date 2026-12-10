// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/ir/expr.hpp"
#include "tessera/stage/frame_program.hpp"

#include <cstddef>
#include <string>
#include <vector>

// IR expression -> frame program (ADR-126, docs/design/stage/expressions-and-pipeline.md section
// 4). The one compiler behind both the evaluated path (the evaluator hookup of element_tree.hpp)
// and the generated C++, so the two cannot disagree on the program: they differ only in how the
// host supplies the constants of the clock free subtrees.

namespace tessera::compiler::ir {

// A clock free subtree that is not a plain number: the op at `op_index` is a constant whose value
// the host computes by evaluating `expr` (the evaluator, or the C++ the codegen emits).
struct FrameInput {
    std::size_t op_index = 0;
    const Expr* expr = nullptr;
};

struct CompiledFrame {
    stage::FrameProgram program;
    std::vector<FrameInput> inputs;
    std::string error; // empty on success
};

// Compiles `expr` (which may or may not read the clock). The grammar and the 64 op limit are those
// of ir::check_frame_expr; an expression outside it yields `error` and an empty program.
[[nodiscard]] CompiledFrame compile_frame_expr(const Expr& expr);

} // namespace tessera::compiler::ir
