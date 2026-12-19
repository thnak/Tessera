// SPDX-License-Identifier: MIT

// ADR-135: the generated half of the `<FlowFigure>` element.
//
// A FlowFigure is a 2D box in the scene (a View node with the usual attributes, emitted by the
// ordinary node path) plus a data-only figure compiled once by `figure::FlowFigureBuilder`. Its
// children are `FlowFigureItem` data nodes, not scene nodes, so the root's descendant subtree is
// skipped like a Stage's 3D elements. The figure is authored as literals only, so the generated
// base builds it once in build() (guarded by `flow_figure_<k>_built_`) and leaves the compiled
// figure and its player behind for the developer class through accessors.
//
// String ids of a TSX item (`<FlowNode id="a">`) are resolved to numeric FlowNodeIds by
// declaration order, starting at 1; the edges, steps, cues and emphases refer to those numeric
// ids. That keeps the generated builder calls free of a name table at run time.
//
// Emission is conditional on the plan having a FlowFigure, so every other component generates not
// one byte of it.

#pragma once

#include "plan/emit_dynamic.hpp"

#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

// The FlowFigure nodes of `root` in pre-order, not descending into a FlowFigure (its descendants
// are FlowFigureItem data, not scene nodes).
[[nodiscard]] std::vector<const ir::Node*> collect_flow_figure_nodes(const ir::Node& root);

// Private members of every FlowFigure of the plan.
void emit_flow_figure_fields(CppWriter& writer, const DynamicPlan& plan);
// Method declarations of every FlowFigure of the plan.
void emit_flow_figure_declarations(CppWriter& writer, const DynamicPlan& plan);
// Public accessors for the developer class: the compiled figure, its player, its build error.
void emit_flow_figure_accessors(CppWriter& writer, const ir::Node& root);
// The definition: `build_flow_figure_<k>()` builds the figure once, stores the error on a rejected
// figure, and starts the player on success.
[[nodiscard]] bool emit_flow_figure_sources(CppWriter& writer, const ir::Component& component,
                                            const DynamicPlan& plan, std::string& error);
// The statements build() runs: build every figure once, before the first frame.
void emit_flow_figure_build(CppWriter& writer, const DynamicPlan& plan);

} // namespace tessera::compiler::codegen::internal
