// SPDX-License-Identifier: MIT

// The query half of `DynamicPlan` (docs/design/compiler.md section 11). Split from
// `emit_dynamic_plan.cpp`, which is the walk that fills the plan.

#include "emit_dynamic_plan_query.hpp"

#include <string_view>

namespace tessera::compiler::codegen::internal {
namespace {

std::optional<std::int64_t> integer_literal(const ir::Expr* expr) {
    if (expr == nullptr || expr->kind != ir::ExprKind::Literal) {
        return std::nullopt;
    }
    if (const auto* integer = std::get_if<std::int64_t>(&expr->literal)) {
        return *integer;
    }
    if (const auto* number = std::get_if<double>(&expr->literal)) {
        return static_cast<std::int64_t>(*number);
    }
    return std::nullopt;
}

} // namespace

const DynamicGroup* DynamicPlan::group(unsigned parent_ordinal) const {
    for (const DynamicGroup& group : groups) {
        if (group.parent_ordinal == parent_ordinal) {
            return &group;
        }
    }
    return nullptr;
}

const ListTemplate* DynamicPlan::list(unsigned ordinal) const {
    for (const ListTemplate& list : lists) {
        if (list.ordinal == ordinal) {
            return &list;
        }
    }
    return nullptr;
}

const PresenceGroup* DynamicPlan::presence_group(unsigned id) const {
    for (const PresenceGroup& entry : presence_groups) {
        if (entry.id == id) {
            return &entry;
        }
    }
    return nullptr;
}

const ListTemplate* DynamicPlan::virtual_collection(unsigned container_ordinal) const {
    for (const ListTemplate& list : lists) {
        if (list.is_virtual && list.container_ordinal == container_ordinal) {
            return &list;
        }
    }
    return nullptr;
}

DynamicChildKind DynamicPlan::child_kind(unsigned parent_ordinal, unsigned child_ordinal) const {
    const DynamicGroup* owning = group(parent_ordinal);
    if (owning == nullptr) {
        return DynamicChildKind::Static;
    }
    for (const DynamicChild& child : owning->children) {
        if (child.kind != DynamicChildKind::Static && child.ordinal == child_ordinal) {
            return child.kind;
        }
    }
    return DynamicChildKind::Static;
}

bool DynamicPlan::lazy_branch(unsigned child_ordinal) const {
    for (const DynamicGroup& owning : groups) {
        for (const DynamicChild& child : owning.children) {
            if (child.lazy && child.ordinal == child_ordinal) {
                return true;
            }
        }
    }
    return false;
}

bool DynamicPlan::has_idle_branches() const {
    for (const DynamicGroup& owning : groups) {
        for (const DynamicChild& child : owning.children) {
            if (child.lazy && child.idle) {
                return true;
            }
        }
    }
    return false;
}

bool DynamicPlan::has_lazy_branches() const {
    for (const DynamicGroup& owning : groups) {
        for (const DynamicChild& child : owning.children) {
            if (child.lazy) {
                return true;
            }
        }
    }
    return false;
}

bool plan_has_presence(const DynamicPlan& plan) {
    return plan.has_presence;
}

bool plan_has_presence_children(const DynamicPlan& plan, unsigned parent_ordinal) {
    for (const PresenceGroup& group : plan.presence_groups) {
        if (group.parent_ordinal == parent_ordinal && group.list_ordinal == 0) {
            return true;
        }
    }
    return false;
}

std::string slot_list_table_prefix(unsigned ordinal) {
    return "slot_list_" + std::to_string(ordinal);
}

std::string branch_member(unsigned ordinal, std::string_view suffix) {
    return "branch_" + std::to_string(ordinal) + "_" + std::string(suffix);
}

std::string item_table_prefix(const ListTemplate& list) {
    // A virtual table is named after its collection node (the host applies a window to it); an
    // eager list table is named after its template node. Members append their own `_` suffix
    // (`virtual_3_items_`, `list_5_keys_`).
    if (list.is_virtual) {
        return "virtual_" + std::to_string(list.container_ordinal);
    }
    return "list_" + std::to_string(list.ordinal);
}

std::optional<std::int64_t> virtual_integer_literal(const ir::Expr* expr) {
    return integer_literal(expr);
}

bool list_parks_rows(const ListTemplate& list) {
    return !list.is_virtual && !list_is_windowed(list) && !list.presence;
}

bool list_is_windowed(const ListTemplate& list) {
    // ADR-139: a presence-controlled keyed list keeps its exiting rows in the eager table; the
    // windowed row-recycling emit is a separate shape.
    return !list.is_virtual && !list.presence && list.node != nullptr &&
           list.node->loop.has_value() && !list.node->loop->windowing.empty();
}

bool plan_has_windowed_lists(const DynamicPlan& plan) {
    for (const ListTemplate& list : plan.lists) {
        if (list_is_windowed(list)) {
            return true;
        }
    }
    return false;
}

bool plan_has_virtual_lists(const DynamicPlan& plan) {
    for (const ListTemplate& list : plan.lists) {
        if (list.is_virtual) {
            return true;
        }
    }
    return false;
}

LocalBindings list_locals(const ListTemplate& list, std::string_view index_cpp) {
    LocalBindings locals;
    locals.push_back(LocalBinding{list.item, list.item, list.element_type});
    if (!list.index.empty()) {
        locals.push_back(LocalBinding{list.index, std::string(index_cpp), "int"});
    }
    return locals;
}

} // namespace tessera::compiler::codegen::internal
