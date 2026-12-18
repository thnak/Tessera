// SPDX-License-Identifier: MIT

// `<Markdown>` lowering (docs/specs/components/Markdown.md, issue #1615): `source` is required,
// `label` becomes the accessible region name (default "Document"), and the host node always
// carries the `tmd` class so the document stylesheet applies.

#include "node_lowering_internal.hpp"

#include <string>
#include <utility>
#include <variant>

namespace tessera::compiler::lowering::internal {

bool apply_markdown_node(NodeState& state, const jsx::JsxNode& element, ir::Node& node) {
    const auto source = node.props.find("source");
    if (source == node.props.end() || !source->second) {
        fail_node(state, "TESSERA_JSX_PROP_REQUIRED", "`<Markdown>` needs a `source` prop",
                  element.tag_span, "write `source=\"...\"` or `source={text}`");
        return false;
    }
    const auto label = node.props.find("label");
    if (label != node.props.end() && label->second) {
        if (node.props.find("aria-label") == node.props.end()) {
            node.props["aria-label"] = std::move(label->second);
        }
        node.props.erase(label);
    } else if (node.props.find("aria-label") == node.props.end()) {
        node.props["aria-label"] = ir::make_literal("Document");
    }
    const auto existing = node.props.find("className");
    if (existing == node.props.end() || !existing->second) {
        node.props["className"] = ir::make_literal("tmd");
    } else if (existing->second->kind == ir::ExprKind::Literal) {
        if (const auto* text = std::get_if<std::string>(&existing->second->literal);
            text != nullptr && !text->empty()) {
            existing->second = ir::make_literal("tmd " + *text);
        } else {
            existing->second = ir::make_literal("tmd");
        }
    } else {
        existing->second =
            ir::make_binary("+", ir::make_literal("tmd "), std::move(existing->second));
    }
    return true;
}

} // namespace tessera::compiler::lowering::internal
