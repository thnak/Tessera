// SPDX-License-Identifier: MIT

// One node and its subtree -> native C++ (docs/design/compiler.md section 11). The per-node
// emission order is part of the contract, and it is the call list below, in this order:
//
//    1. emit_node_prelude         reject the node kinds and expressions codegen cannot emit
//    2. emit_node_creation        the node comment and `std::make_unique<Node>`
//    3. emit_element_kind         element kind, and the virtual collection's item table
//    4. emit_dynamic_metadata_pointers  the node pointers apply_state() refreshes
//       emit_item_metadata_pointers   the node pointers the per-item content pass re-applies to
//    5. emit_element_metadata     id, className, automationId, role, part
//    6. emit_aria_attributes      aria-*, and `Path.label` as the accessible name
//    7. emit_controlled_lookup    the controlled text field, when this node is one
//    8. emit_inline_style         the literal inline style declarations
//    9. emit_event_bindings       scene events and `onSizeChange`
//   10. emit_controlled_input_wiring  the editor, runtime and change-binding members
//   11. emit_ref_assignments      the `useRef` targets pointing at this node
//   12. emit_focusability         focusable kinds and the focus flags
//   13. emit_scroll_flags         the scroll axis flags
//   14. emit_paint_payload        the text payload (inline spans, static, per-item, dynamic)
//   15. emit_image_paint_group    the raster-image payload of an `Image`
//   16. emit_path_paint           the vector payload of a `Path`
//   17. emit_dynamic_group_parent the parent pointer a dynamic child set attaches to
//   18. the child loop            one recursive emit_node per child, in IR order
//   19. emit_span_paint_data      the inline-span payload, once the children exist
//   20. emit_virtual_item_template_skip  the item template build_item_<n>() owns
//
// A conditional branch is a child with `condition`: it is built into its generated ownership slot
// and attached by apply_state(). A list template (a child with `loop`) is not built here; its nodes
// are produced per item by the generated build_item_<n>().

#include "core/emit_common.hpp"
#include "emit_markdown.hpp"
#include "emit_media.hpp"
#include "emit_node.hpp"
#include "emit_overlay.hpp"
#include "emit_stage.hpp"
#include "emit_suspense.hpp"
#include "emit_template.hpp"
#include "props/emit_props.hpp"
#include "props/emit_slots.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

namespace tessera::compiler::codegen::internal {
namespace {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

// Steps 2-13 for a node that creates a scene node: everything about the node itself.
bool emit_node_self(NodeEmitContext& context) {
    if (!emit_node_creation(context) || !emit_element_kind(context)) {
        return false;
    }
    emit_dynamic_metadata_pointers(context);
    emit_item_metadata_pointers(context);
    if (!emit_element_metadata(context) || !emit_aria_attributes(context)) {
        return false;
    }
    emit_controlled_lookup(context);
    if (!emit_inline_style(context)) {
        return false;
    }
    if (!emit_event_bindings(context)) {
        return false;
    }
    // Issue #1199: the item-scoped scene-event adapter, after the event bindings skip the generic
    // context. It is emitted here so the node variable is known but before the children are added.
    emit_node_event_capture_bindings(context);
    if (!context.error.empty()) {
        return false;
    }
    emit_controlled_input_wiring(context);
    emit_ref_assignments(context);
    emit_focusability(context);
    emit_scroll_flags(context);
    if (!emit_paint_payload(context) || !emit_image_paint_group(context) ||
        !emit_path_paint(context)) {
        return false;
    }
    return true;
}

// ADR-133: the Fragment root of a multi-root component owns no node. Its variable is build()'s
// `parent`, so every root is appended where the caller wrote the instance; a component whose root
// count can change records where its roots start for its own walk.
void emit_fragment_creation(NodeEmitContext& context) {
    NodeEmitState& state = context.state;
    ++state.next_id;
    context.ordinal = state.next_var;
    context.variable = "node_" + std::to_string(state.next_var++);
    context.writer.line("// " + context.node.id +
                        " (the Fragment root, ADR-133: its roots are appended to `parent`)");
    context.writer.line("tessera::ui::Node* const " + context.variable + " = &parent;");
    if (state.plan != nullptr && state.plan->group(context.ordinal) != nullptr) {
        context.writer.line("this->roots_index_ = parent.children().size();");
    }
}

} // namespace

bool emit_node(CppWriter& writer, const ir::Node& node, NodeEmitState& state, std::string& variable,
               std::string& error) {
    NodeEmitContext context(writer, node, state, variable, error);
    switch (emit_node_prelude(context)) {
    case NodeEmitContext::Outcome::Failed:
        return false;
    case NodeEmitContext::Outcome::Emitted:
        return true;
    case NodeEmitContext::Outcome::Proceed:
        break;
    }
    if (node.kind == ir::NodeKind::Overlay) {
        return emit_overlay_node(context);
    }
    if (node.kind == ir::NodeKind::Fragment) {
        emit_fragment_creation(context);
    } else {
        // Map the node's creation and setup to its TSX element (issue #1843): a breakpoint on the
        // element's line in `.tsx` resolves to these executable statements instead of a generated
        // header line. The opening marker sits after the node comment in `emit_node_creation`, so
        // `#line` names the `make_unique` statement; the end marker closes the mapped region here.
        const bool mapped = state.markers != nullptr && line_map_usable(node.source);
        if (!emit_node_self(context)) {
            return false;
        }
        if (mapped) {
            writer.line(std::string(kLineMapEnd));
        }
    }
    if (node.kind == ir::NodeKind::Markdown && !emit_markdown_node(context)) {
        return false;
    }
    emit_media_node(context);
    emit_dynamic_group_parent(context);
    // ADR-067 item 2: a Suspense boundary is a static node whose own child set swaps between two
    // subtrees, so it emits both into their ownership slots instead of the normal child loop.
    if (node.kind == ir::NodeKind::Suspense) {
        if (!emit_suspense_children(context)) {
            return false;
        }
        emit_span_paint_data(context);
        emit_virtual_item_template_skip(context);
        return true;
    }
    // ADR-126: a Stage's descendants are data (Stage3D nodes), not scene nodes; the generated base
    // builds the scene from them in apply_state(). The pre-order counters still advance past them
    // so every later ordinal stays aligned with the other collectors.
    if (node.kind == ir::NodeKind::Stage) {
        const unsigned skipped = descendant_count(node);
        writer.line("// " + node.id + " (a Stage: its " + std::to_string(skipped) +
                    " 3D element(s) are built into a scene by apply_state())");
        state.next_id += skipped;
        state.next_var += skipped;
        emit_span_paint_data(context);
        emit_virtual_item_template_skip(context);
        return true;
    }
    // ADR-135: a FlowFigure's descendants are data (FlowFigureItem nodes), not scene nodes; the
    // generated base compiles them into the figure in build(). The counters advance past them so
    // ordinals stay aligned with the plan walk, exactly as for a Stage.
    if (node.kind == ir::NodeKind::FlowFigure) {
        const unsigned skipped = descendant_count(node);
        writer.line("// " + node.id + " (a FlowFigure: its " + std::to_string(skipped) +
                    " data item(s) are compiled into the figure by build())");
        state.next_id += skipped;
        state.next_var += skipped;
        emit_span_paint_data(context);
        emit_virtual_item_template_skip(context);
        return true;
    }
    // The child loop's own node is the parent a static boundary attaches to.
    const std::string outer_parent = state.parent_variable;
    state.parent_variable = variable;
    for (std::size_t child_index = 0; child_index < node.children.size(); ++child_index) {
        const ir::Node& child = node.children[child_index];
        const unsigned child_ordinal = state.next_id;
        const DynamicChildKind kind = state.plan != nullptr
                                          ? state.plan->child_kind(context.ordinal, child_ordinal)
                                          : DynamicChildKind::Static;
        if (child.kind == ir::NodeKind::Slot) {
            // Section 3.4 and ADR-131: the callee's slot position. The caller's nodes were already
            // created and handed over through the build() parameter, so attaching them is all
            // that happens here.
            const std::string slot = slot_ident(child.name);
            if (state.slot_variable.empty() || slot_type(state.component, child.name).empty()) {
                return fail(error, "a Slot (`" + child.id +
                                       "`) needs the component's declaration of its slot prop");
            }
            if (child.slot_index) {
                // An indexed slot: the entries are owned here and apply_state() attaches the one
                // at the index (emit_conditional.cpp).
                writer.line("// " + child.id + " (indexed slot `" + child.name +
                            "`: one entry attaches here)");
                writer.line("this->" + slot + "_owned_ = std::move(" + slot + ");");
                writer.line("this->" + slot + "_live_.assign(this->" + slot +
                            "_owned_.size(), nullptr);");
                ++state.next_id;
                ++state.next_var;
                continue;
            }
            if (kind != DynamicChildKind::Static) {
                return fail(error,
                            "a Slot (`" + child.id + "`) cannot be a conditional or list child");
            }
            writer.line("// " + child.id + " (the caller's slot content attaches here)");
            if (state.module != nullptr &&
                slot_needs_position(*state.module, state.component, child.name)) {
                writer.line("this->" + slot + "_parent_ = " + variable + ".get();");
                writer.line("this->" + slot + "_index_ = " + variable + "->children().size();");
                writer.line("this->" + slot + "_count_ = " + slot + ".size();");
            }
            writer.open("for (auto& slot_node : " + slot + ")");
            writer.line(variable + "->add_child(std::move(slot_node));");
            writer.close("");
            ++state.next_id;
            ++state.next_var;
            continue;
        }
        if (kind == DynamicChildKind::List) {
            const ListTemplate* list = state.plan->list(child_ordinal);
            writer.line("// " + child.id +
                        " is a list template: its items are built by build_item_" +
                        std::to_string(child_ordinal) + "() (bounded item table)");
            if (list == nullptr) {
                return fail(error, "the list template `" + child.id + "` is missing from the plan");
            }
            state.next_id = list->subtree_end;
            state.next_var = list->subtree_end;
            continue;
        }
        // ADR-149 Phase 0: a fully static subtree becomes one constexpr template table instead of
        // the per-node straight-line construction. Nothing is written and the normal path below
        // runs when the subtree is not eligible. An inline-span parent records its children's ids,
        // so it never takes this path.
        if (kind == DynamicChildKind::Static && context.span_paint.empty()) {
            if (emit_data_driven_subtree(writer, child, state, variable, error)) {
                continue;
            }
            if (!error.empty()) {
                return false;
            }
        }
        // A lazy branch's subtree is built by its own function on the first show (React mounts a
        // branch when its condition first holds), so it goes to a side buffer, led by the push of
        // its instance's props (the callee's build() reads them).
        const bool lazy = kind == DynamicChildKind::Conditional && state.item_out.empty() &&
                          state.plan != nullptr && state.plan->lazy_branch(child_ordinal);
        CppWriter lazy_writer;
        lazy_writer.indent = writer.indent;
        if (lazy) {
            const auto instance = std::find_if(
                state.instances->begin(), state.instances->end(),
                [&](const ComponentInstance& entry) { return entry.ordinal == child_ordinal; });
            if (instance == state.instances->end() ||
                !emit_instance_props(lazy_writer, state.component, state.module->types,
                                     state.plan->dirty, *instance, true, error)) {
                return error.empty()
                           ? fail(error, "lazy branch `" + child.id + "` has no collected instance")
                           : false;
            }
        }
        CppWriter& branch_writer = lazy ? lazy_writer : writer;
        std::string child_variable;
        if (!emit_node(branch_writer, child, state, child_variable, error)) {
            return false;
        }
        if (child_variable.empty() && child.kind == ir::NodeKind::Component) {
            continue; // a multi-root instance appended its roots to this node (ADR-133)
        }
        // The child's id is read before `add_child` moves the pointer away (reading it after is a
        // null dereference).
        if (!context.span_paint.empty() && child.kind == ir::NodeKind::Text &&
            child_index < context.span_ranges.size()) {
            const auto& [begin, end] = context.span_ranges[child_index];
            writer.line(context.span_paint + ".spans_mut().push_back(tessera::ui::PaintSpan{" +
                        "static_cast<std::uint64_t>(" + child_variable + "->id()), " +
                        std::to_string(begin) + "u, " + std::to_string(end) + "u});");
        }
        if (kind == DynamicChildKind::Conditional) {
            if (state.item_out.empty()) {
                branch_writer.line("this->" + branch_member(child_ordinal, "owned_") +
                                   " = std::move(" + child_variable + ");");
                if (lazy) {
                    // The branch joins its owner's lifecycle the way a late list item does.
                    const std::string instance_name = "this->" + instance_member(child_ordinal);
                    branch_writer.line("this->" + branch_member(child_ordinal, "built_") +
                                       " = true;");
                    const auto entry =
                        std::find_if(state.instances->begin(), state.instances->end(),
                                     [&](const ComponentInstance& item) {
                                         return item.ordinal == child_ordinal;
                                     });
                    // An instance that uses services mounts with the context the owner kept.
                    branch_writer.line(entry != state.instances->end() && entry->services
                                           ? "if (this->mounted_) { tessera::appfw::mount_child(" +
                                                 instance_name + ", this->mount_context_); }"
                                           : "if (this->mounted_) { " + instance_name +
                                                 ".mount(); }");
                    branch_writer.line("if (this->scheduler_ != nullptr) { " + instance_name +
                                       ".attach_scheduler(*this->scheduler_); }");
                    // A component that reads a service renders for real only after mount (its
                    // observables resolve there), which the host's `update()` after `mount()` does
                    // for a built tree, so a branch mounted late does it itself.
                    branch_writer.line("if (this->mounted_) { " + instance_name + ".update(); }");
                    state.lazy_bodies.emplace_back(child_ordinal, std::move(lazy_writer.text));
                }
            } else {
                writer.line(state.item_out + ".branch_" + std::to_string(child_ordinal) +
                            "_owned = std::move(" + child_variable + ");");
            }
        } else if (child.kind == ir::NodeKind::Overlay) {
            // ADR-081: the host mounts the content, so the parent attaches nothing for it.
            writer.line("// " + child.id + " (an Overlay is mounted by the host while open)");
        } else if (child.kind == ir::NodeKind::Suspense) {
            // ADR-067 item 2: a static boundary attaches its own live subtree at this position, so
            // the parent must not attach anything for it.
            writer.line("// " + child.id + " (a Suspense boundary attaches its live subtree)");
        } else {
            writer.line(variable + "->add_child(std::move(" + child_variable + "));");
        }
    }
    emit_span_paint_data(context);
    emit_virtual_item_template_skip(context);
    state.parent_variable = outer_parent;
    return true;
}

} // namespace tessera::compiler::codegen::internal
