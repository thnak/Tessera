// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "emit_dynamic.hpp"

#include <optional>
#include <span>
#include <string>
#include <vector>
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

} // namespace tessera::compiler::codegen::internal
