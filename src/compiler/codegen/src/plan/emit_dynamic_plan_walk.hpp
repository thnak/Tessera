// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "emit_dynamic.hpp"
#include "emit_dynamic_plan_util.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

// The dynamic-plan walk state (docs/design/compiler.md section 11), shared by
// emit_dynamic_plan.cpp (the walk itself) and emit_dynamic_plan_template.cpp (template and
// virtual-collection collection), split out of emit_dynamic_plan.cpp at its size budget.
namespace tessera::compiler::codegen::internal {

using plan_detail::declared_field_type;
using plan_detail::fail;
using plan_detail::list_element_type;
using plan_detail::loop_source_type;
using plan_detail::mentions_loop_local;
using plan_detail::reserved_loop_local;
using plan_detail::starts_with;

struct PlanWalk {
    const ir::Component& component;
    // The module's record type table, so a text/key/condition position can resolve a dotted
    // member read (#827).
    std::span<const ir::RecordType> records;
    DynamicPlan& plan;
    std::string& error;
    unsigned ordinal = 0;
    bool in_template = false;
    unsigned template_ordinal = 0; // the enclosing template's loop-node ordinal while in a template
    std::size_t current_list = 0;  // index into plan.lists while walking a template subtree
    const ir::IrModule* module = nullptr; // resolves multi-root instances (ADR-133)
    bool walk(const ir::Node& node, unsigned parent_ordinal, bool is_root,
              bool is_virtual_template_root = false);
    bool validate_template_node(const ir::Node& node, unsigned node_ordinal, bool is_template_root);
    bool validate_template_loop(const ir::Node& node, const ir::Loop& loop,
                                std::string& element_type, std::string& element_cpp,
                                const LocalBindings& outer);
    bool collect_template(const ir::Node& node, unsigned node_ordinal, unsigned parent_ordinal);
    bool collect_virtual_collection(const ir::Node& node, unsigned node_ordinal);
    bool collect_text_site(const ir::Node& node, unsigned node_ordinal);
    // Registers a loop node inside a list template as an inner list of the current template: its
    // table lives in the outer item's record, and its source, key and rows also see the outer loop
    // names. Returns false with `error` set for the shapes that stay unsupported.
    bool collect_inner_list(const ir::Node& node, unsigned node_ordinal, unsigned parent_ordinal);
    [[nodiscard]] LocalBindings template_locals() const;
};

} // namespace tessera::compiler::codegen::internal
