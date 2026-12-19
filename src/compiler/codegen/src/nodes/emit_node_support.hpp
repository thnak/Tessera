// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "emit_node.hpp"
#include "plan/emit_dynamic.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// Small helpers of the node emitter (docs/design/compiler.md section 11): the deterministic node
// comment, literal-string and automation-id decoding, and the list-template text-site lookup. They
// live in their own translation unit so emit_node.cpp stays the node-walk emitter.
namespace tessera::compiler::codegen::internal {

// Metadata and event targets that still have no runtime API are recorded in a deterministic
// comment.
[[nodiscard]] std::string node_comment(const ir::Node& node);

// `ui/App.tsx:12:3`, the source location named in codegen rejection messages.
[[nodiscard]] std::string node_location(const ir::Node& node);

// The canonical text of an inline style expression the builder can apply without an expression
// evaluation (a literal or a folded all-text template), or nullopt when `apply_state()` computes
// it; moved from the attributes unit to keep it under the source-size limit.
[[nodiscard]] std::optional<std::string> static_inline_style_literal(const ir::Expr& expr);

// The item-builder text site for `ordinal`, or nullptr when the node is not an interpolated
// template text node.
[[nodiscard]] const ListTextSite* find_text_site(const std::vector<ListTextSite>* sites,
                                                 unsigned ordinal);

// The generated `node_N` id expression for a node (the IR `uiId` when numeric, otherwise the
// pre-order placeholder; inside a list item the template id is offset by the item index).
[[nodiscard]] std::string node_id_text(const ir::Node& node, NodeEmitState& state,
                                       std::string& error);

} // namespace tessera::compiler::codegen::internal
