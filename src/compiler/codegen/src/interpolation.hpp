// SPDX-License-Identifier: MIT

#pragma once

#include "codegen_internal.hpp"
#include "emit_controlled.hpp"
#include "emit_dynamic.hpp"
#include "value_ops.hpp"

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Text interpolation and the generated update path (docs/design/compiler.md section 11). The value
// typing/hash helpers live in value_ops.hpp so the keyed-list item content pass shares them.
namespace tessera::compiler::codegen::internal {

// Walks the node tree in the same pre-order as emit_node and collects the nodes whose text is not a
// static literal (a string literal or an all-text template). A list template subtree is skipped:
// its text is per item and its interpolation goes through the generated per-item content pass. Sets
// `error` for a text expression with no printable C++ type.
[[nodiscard]] bool collect_dynamic_text(const ir::Node& node, const ir::Component& component,
                                        std::span<const ir::RecordType> records, unsigned& ordinal,
                                        std::vector<DynamicText>& entries, std::string& error);

// A static text payload: a string literal or an all-text template folded by codegen.
[[nodiscard]] std::optional<std::string> static_text_value(const ir::Expr* expr);

// Emits the per-file `format_value` helpers into the generated .cpp (anonymous namespace).
void emit_format_helpers(CppWriter& writer);

// Walks the node tree in pre-order and collects interpolated element metadata values. List template
// subtrees are skipped (the per-item content pass re-applies them from the item record).
[[nodiscard]] bool collect_dynamic_metadata(const ir::Node& node, const ir::Component& component,
                                            std::span<const ir::RecordType> records,
                                            unsigned& ordinal,
                                            std::vector<DynamicMetadata>& entries,
                                            std::string& error);

// Records the dynamic element metadata of one node into the enclosing list template's sites (issue
// #1240): the plan walk calls it for every template node with the template's own loop locals, and
// `apply_item_<n>()` re-applies a changed value out of the item record. A component instance's
// props are the callee's, not the node's metadata, so they are skipped.
[[nodiscard]] bool collect_node_metadata_sites(const ir::Node& node, const ir::Component& component,
                                               std::span<const ir::RecordType> records,
                                               const LocalBindings& locals, unsigned ordinal,
                                               std::vector<ListMetadataSite>& sites,
                                               std::string& error);

// The generated member base for one dynamic metadata field (`meta_3_class`).
[[nodiscard]] std::string metadata_member(const DynamicMetadata& entry);

// Emits the node setter for one dynamic metadata value and the dirty mark a selector input needs:
// `node_expr->set_class_name(value_expr);` and so on. Shared by apply_state() (component-level
// metadata) and apply_item_<n>() (per-item metadata, issue #1240).
void emit_metadata_apply(CppWriter& writer, MetadataField field, std::string_view name,
                         std::string_view node_expr, std::string_view value_expr);

// Emits `<Name>::apply_state()`: the instance props first, then the form controller's Field
// refresh, then the dynamic child-set groups, then interpolated text and metadata, then the
// controlled-editor sync. `has_props` emits the `apply_props()` call that refreshes the declared
// props of the owned component instances.
[[nodiscard]] bool emit_apply_state(CppWriter& writer, const ir::Component& component,
                                    std::span<const ir::RecordType> records,
                                    const std::vector<DynamicText>& text_entries,
                                    const std::vector<DynamicMetadata>& metadata_entries,
                                    const std::vector<ControlledInput>& controlled_inputs,
                                    const DynamicPlan& plan, const FormPlan& forms, bool has_props,
                                    bool has_custom_elements, std::string& error,
                                    std::span<const ComponentInstance> instances = {});

} // namespace tessera::compiler::codegen::internal
