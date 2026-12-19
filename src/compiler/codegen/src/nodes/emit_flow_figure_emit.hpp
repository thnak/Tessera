// SPDX-License-Identifier: MIT

// ADR-135: the builder-call emitter of one `<FlowFigure>` body, split from emit_flow_figure.cpp
// so each file stays under the 500-line hard limit. `emit_flow_figure_body` writes the
// `FlowFigureBuilder` statements of a figure root; the caller owns the surrounding function and the
// player start.

#pragma once

#include "plan/emit_dynamic.hpp"

#include <string>

namespace tessera::compiler::codegen::internal {

// Emits the builder statements of `root` into an open `build_flow_figure_<k>()` body, in the order
// size/timing, nodes, edges, tasks, cues, emphasis. False with `error` set for a malformed literal
// or an unresolved string id (`TESSERA_CODEGEN_FLOWFIGURE`).
[[nodiscard]] bool emit_flow_figure_body(CppWriter& writer, const ir::Node& root,
                                         std::string& error);

} // namespace tessera::compiler::codegen::internal
