// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "emit_node.hpp"
#include "emit_node_groups.hpp"

#include <string>
#include <string_view>
#include <vector>

// Markdown intrinsic emission (docs/specs/components/Markdown.md, issue #1615): the generated base
// owns one MarkdownBinding per Markdown node, parses its source once per distinct value, and
// renders the parsed blocks into scene children under the host node.
namespace tessera::compiler::codegen::internal {

struct MarkdownSite {
    unsigned ordinal = 0; // pre-order ordinal, matching node_N and the metadata table
    const ir::Node* node = nullptr;
};

// Walks the node tree in the same pre-order as emit_node and the metadata collectors.
[[nodiscard]] std::vector<MarkdownSite> collect_markdown_sites(const ir::Node& root);

// Header: the MarkdownBinding include and one optional member per Markdown node.
void emit_markdown_header_include(CppWriter& writer, const std::vector<MarkdownSite>& sites);
void emit_markdown_declarations(CppWriter& writer, const std::vector<MarkdownSite>& sites);

// The generated member name (`markdown_3_`) of the binding of one node.
[[nodiscard]] std::string markdown_member(unsigned ordinal);

// Emits the binding construction, its initial source (literal or the current dynamic metadata
// value) and the onLink callback wiring. A no-op for every other node.
[[nodiscard]] bool emit_markdown_node(NodeEmitContext& context);

} // namespace tessera::compiler::codegen::internal
