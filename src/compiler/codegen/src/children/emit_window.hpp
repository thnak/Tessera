// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "plan/emit_dynamic.hpp"

#include <string>

namespace tessera::compiler::codegen::internal {

void emit_window_members(CppWriter& writer, const ListTemplate& list);

// `scroll_list_<n>_to` and `ensure_list_<n>_row` for every windowed list (declarations).
void emit_window_method_declarations(CppWriter& writer, const DynamicPlan& plan);

void emit_window_helper(CppWriter& writer);

// Inside apply_list, after the key/order hash: the window decision, the spacer extents and the
// window's contribution to the order hash.
void emit_window_prelude(CppWriter& writer, const ListTemplate& list);

void emit_window_spacer_before_rows(CppWriter& writer, const ListTemplate& list);

void emit_window_spacers_after_rows(CppWriter& writer, const ListTemplate& list);

[[nodiscard]] bool emit_window_sync(CppWriter& writer, const ir::Component& component,
                                    const DynamicPlan& plan, std::string& error);

} // namespace tessera::compiler::codegen::internal
