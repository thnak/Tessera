// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "plan/emit_dynamic.hpp"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

// Nested lists (docs/design/compiler-node-state.md section 6): a `.map` inside a list template.
// The inner list uses the same generated builder, content pass and keyed reconcile as a top-level
// list; only its table lives in the outer item's record, and its member functions take that record
// and the outer loop values. These helpers are the few places where the two differ.
namespace tessera::compiler::codegen::internal {

// The trailing parameters of an inner list's member functions, empty for a top-level list:
// `, Item_<o>& tessera_outer, const T& group, std::size_t tessera_outer_index`.
[[nodiscard]] std::string outer_params(const ListTemplate& list);

// The matching call arguments from inside an inner member function (empty for a top-level list).
[[nodiscard]] std::string outer_args(const ListTemplate& list);

// Opens an inner member function: binds the record's table to the names a top-level table has, so
// the body below reads the same, and marks the outer values used. Nothing for a top-level list.
void emit_inner_preamble(CppWriter& writer, const ListTemplate& list);

// The table fields one outer item record holds for one inner list.
void emit_inner_table_fields(CppWriter& writer, unsigned inner_ordinal);

// Runs `body(row, ordinals)` inside a loop over every inner row of the outer record `record` that
// has component instances. Writes nothing when no inner list has any.
void for_each_inner_instance_row(
    CppWriter& writer, const ListTemplate& outer, std::string_view record,
    const std::function<void(const std::string& row, const std::vector<unsigned>& ordinals)>& body);

[[nodiscard]] bool has_inner_instances(const ListTemplate& outer);

} // namespace tessera::compiler::codegen::internal
