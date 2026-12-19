// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "events/emit_controlled.hpp"
#include "events/emit_events.hpp"
#include "expr/value_ops.hpp"
#include "plan/emit_dynamic.hpp"

#include <string>
#include <vector>

// Node-tree emission shared by build() (the static tree plus detached conditional branches) and the
// generated list-item builders (docs/design/compiler.md section 11).
namespace tessera::compiler::codegen::internal {

// Per-walk state. `next_id` is the pre-order ordinal the collectors use; `next_var` numbers the
// generated `node_N` variables. They advance together, and a skipped list template advances both by
// its subtree size so every later ordinal stays aligned with the plan and the other collectors.
struct NodeEmitState {
    NodeEmitState(const ir::Component& emit_component,
                  const std::vector<EventAdapter>& emit_adapters,
                  const std::vector<DynamicText>& emit_dynamic_text,
                  const std::vector<DynamicMetadata>& emit_dynamic_metadata,
                  const std::vector<ControlledInput>& emit_controlled_inputs,
                  const DynamicPlan* emit_plan)
        : component(emit_component),
          adapters(emit_adapters),
          dynamic_text(emit_dynamic_text),
          dynamic_metadata(emit_dynamic_metadata),
          controlled_inputs(emit_controlled_inputs),
          plan(emit_plan) {}

    const ir::Component& component;
    const std::vector<EventAdapter>& adapters;
    const std::vector<DynamicText>& dynamic_text;
    const std::vector<DynamicMetadata>& dynamic_metadata;
    const std::vector<ControlledInput>& controlled_inputs;
    const DynamicPlan* plan = nullptr;

    // List-template item builder mode: loop locals are visible, node ids carry the item index
    // offset, and interpolated text is recorded for the per-item content pass instead of the
    // component-level dynamic-text table.
    const LocalBindings* locals = nullptr;
    const std::vector<ListTextSite>* text_sites = nullptr;
    // Dynamic element metadata sites of the template being built (issue #1240): recorded so the
    // item record keeps the node pointer the per-item content pass re-applies to.
    const std::vector<ListMetadataSite>* metadata_sites = nullptr;
    std::string index_expr; // `tessera_id_slot` inside an item builder, empty in the static tree
    // Issue #1191: the inner row's id-slot expression inside a retained inner-list builder; empty
    // everywhere else. Combined with `index_expr` (the outer slot) it gives the two-level stride.
    std::string inner_slot_expr;
    std::string text_out;     // `tessera_out.texts` inside an item builder, empty otherwise
    std::string metadata_out; // `tessera_out.meta_nodes` inside an item builder, empty otherwise
    // The item record (`tessera_out`) an item builder writes to: conditional branch slots, dynamic
    // group parents and child component instances of the item live there instead of on the
    // component struct (docs/design/compiler-node-state.md sections 3 and 4). Empty in build().
    std::string item_out;

    // Generated form-state binding of this component, when it owns a library `Form` instance
    // (form_binding.hpp). Empty outside a form component.
    const FormPlan* forms = nullptr;

    // Component composition (emit_composition.cpp): the module supplies the referenced component
    // records, and `slot_variable` names the build() parameter that carries the caller's slot
    // content (empty in a component that does not declare `children`).
    const ir::IrModule* module = nullptr;
    std::string slot_variable;
    // The caller component's collected instances: a per-item instance's prop bindings are read from
    // here while its item builder is emitted (docs/design/compiler-node-state.md section 3).
    const std::vector<ComponentInstance>* instances = nullptr;

    // Issue #1199: inside a list-item builder, the adapters whose scene-event handler reads the
    // loop names, so a node carrying one installs an item-scoped adapter object in the item record.
    // Null outside an item builder or when nothing captures.
    const std::vector<EventAdapter>* capture_adapters = nullptr;

    unsigned next_id = 1;
    unsigned next_var = 1;
    // The generated variable of the node whose child loop is running (ADR-067 spike #661). A
    // `Suspense` boundary is a static node: it attaches its live subtree to *this* node, at the
    // source position the boundary occupies, so it needs the parent's name and not its own.
    std::string parent_variable;
    // The bodies of the lazy conditional branches (`build_branch_<ordinal>()`), in emission order:
    // emit_node writes a lazy branch's subtree here instead of into build().
    std::vector<std::pair<unsigned, std::string>> lazy_bodies;
    // `#line` map of the generated base (issue #78, #1843): non-null when the caller asked for it,
    // so each node's creation statements map to the TSX element that produced them and a debugger
    // breakpoint on an element line lands here.
    LineMapMarkers* markers = nullptr;
};

// Emits `node` and its subtree; `variable` receives the generated variable name of the created
// node. The caller attaches the returned node. Children are attached here, except a dynamic child
// of `node`: a conditional branch is stored in its generated ownership slot, and a list template is
// not built here at all (apply_state() builds its items from the generated item table).
[[nodiscard]] bool emit_node(CppWriter& writer, const ir::Node& node, NodeEmitState& state,
                             std::string& variable, std::string& error);

} // namespace tessera::compiler::codegen::internal
