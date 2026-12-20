// SPDX-License-Identifier: MIT

// ADR-149 Phase 0: emit a fully static subtree as one `constexpr` ComponentTemplateNode table and
// a single instantiate_component() call. Only used when the data-driven switch is active and the
// subtree passes the eligibility rules in emit_template.cpp; every other node keeps the existing
// straight-line emission.
#pragma once

#include "core/codegen_internal.hpp"
#include "emit_node.hpp"

#include <string>

namespace tessera::compiler::codegen::internal {

// Spells `node` and every descendant as rows when the whole subtree is static. `parent_expr` is the
// generated expression naming the parent node (a `node_N` variable, pointer or unique_ptr). Returns
// false and writes nothing when the subtree is not eligible; `error` stays empty on that path (the
// caller falls back to the normal emitter).
[[nodiscard]] bool emit_data_driven_subtree(CppWriter& writer, const ir::Node& node,
                                            NodeEmitState& state, const std::string& parent_expr,
                                            std::string& error);

} // namespace tessera::compiler::codegen::internal
