// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "emit_dynamic.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
namespace tessera::compiler::codegen::internal {

// The generated member-name prefix of one item table: `list_<n>_` for an eager keyed list,
// `virtual_<n>_` for a virtual collection window (both share the Item_<n> shape).
[[nodiscard]] std::string item_table_prefix(const ListTemplate& list);

// The integer value of a literal expression, or nullopt for a dynamic/absent value.
[[nodiscard]] std::optional<std::int64_t> virtual_integer_literal(const ir::Expr* expr);

// True when the list keeps the rows it removed for their key's return (issue #1450): an eager
// keyed list. A windowed or virtual list realizes rows by position and never parks.
[[nodiscard]] bool list_parks_rows(const ListTemplate& list);
[[nodiscard]] bool list_is_field_array(const ListTemplate& list);

// ADR-087 amendment 1 (emit_window.cpp). A windowed list is an eager keyed list whose loop the
// compiler marked `windowing`; `apply_list_<n>` realizes only a row range of it and
// `sync_windowed_lists()` moves that range after layout.
[[nodiscard]] bool list_is_windowed(const ListTemplate& list);

[[nodiscard]] bool plan_has_windowed_lists(const DynamicPlan& plan);

// True when the plan holds a VirtualList/VirtualGrid collection: the component then gets a
// `sync_virtual_lists()` the host's UpdateScheduler calls after layout (issue #1218).
[[nodiscard]] bool plan_has_virtual_lists(const DynamicPlan& plan);

// The loop locals of one list template for emitted C++ statements (the item range-for variable and
// the generated index), shared by the item builder and the content pass. An inner list also sees
// the loop names of the list it is in (`outer_locals`).
[[nodiscard]] LocalBindings list_locals(const ListTemplate& list, std::string_view index_cpp);
// The enclosing loop's names, as an inner list's template reads them (empty for a top-level list).
[[nodiscard]] LocalBindings outer_locals(const ListTemplate& list);

// The template whose subtree most tightly contains the node `ordinal`, or nullptr.
[[nodiscard]] const ListTemplate* innermost_list(const DynamicPlan& plan, unsigned ordinal);

} // namespace tessera::compiler::codegen::internal
