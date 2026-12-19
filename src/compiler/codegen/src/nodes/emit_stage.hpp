// SPDX-License-Identifier: MIT

// ADR-126 (docs/design/stage/delivery.md section 15): the generated half of the `<Stage>` element.
//
// A Stage owns a retained 3D scene, not scene nodes: its 2D side is one ordinary box (a View node
// with the usual attributes and an aria-label from a literal `alt`) and its 3D subtree is data. The
// generated base builds the same `stage::ElementNode` tree the evaluator hookup builds (props read
// from the component's own members, clock reading props compiled to frame programs by
// ir::compile_frame_expr) and hands it to `stage::build_stage`, so compiled and evaluated code
// drive one runtime and the differential test compares scene dumps. The scene is rebuilt only when
// the tree changes; a rejected tree keeps the previous scene and its diagnostics are readable.
//
// Emission is conditional on the plan having a Stage, so every other component generates not one
// byte of it.

#pragma once

#include "plan/emit_dynamic.hpp"

#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

// The Stage nodes of `root` in pre-order, not descending into a Stage (its descendants are Stage3D
// nodes, which are not scene nodes).
[[nodiscard]] std::vector<const ir::Node*> collect_stage_nodes(const ir::Node& root);

// The number of nodes below `node` (its descendants): how far the pre-order counters advance past a
// Stage whose subtree the Stage emission owns.
[[nodiscard]] unsigned descendant_count(const ir::Node& node);

// Private members of every Stage of the plan.
void emit_stage_fields(CppWriter& writer, const DynamicPlan& plan);
// Method declarations of every Stage of the plan.
void emit_stage_declarations(CppWriter& writer, const DynamicPlan& plan);
// Public accessors for the developer class: the scene, the frame runtime, the diagnostics.
void emit_stage_accessors(CppWriter& writer, const ir::Node& root);
// The definitions: `stage_tree_<k>()` builds the element tree, `update_stage_<k>()` rebuilds the
// scene when it changed.
[[nodiscard]] bool emit_stage_sources(CppWriter& writer, const ir::Component& component,
                                      const ir::IrModule& module, const DynamicPlan& plan,
                                      std::string& error);
// The statements apply_state() runs: refresh every Stage from the current state.
void emit_stage_update(CppWriter& writer, const DynamicPlan& plan);

} // namespace tessera::compiler::codegen::internal
