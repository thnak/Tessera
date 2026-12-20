// SPDX-License-Identifier: MIT

// The policy checks that read a lowered IR subtree rather than its source (ADR-122 decision 3):
// an external URL attribute, and the node count the memory report uses.

#include "genui_compile.hpp"
#include "genui_policy.hpp"

#include <string>
#include <string_view>

namespace tessera::genui_spike {
namespace {

namespace ir = tessera::compiler::ir;

std::size_t count_node(const ir::Node& node) {
    std::size_t total = 1;
    for (const ir::Node& child : node.children) {
        total += count_node(child);
    }
    if (node.fallback) {
        total += count_node(*node.fallback);
    }
    if (node.item_template) {
        total += count_node(*node.item_template);
    }
    return total;
}

bool is_external_url(std::string_view text) {
    return text.find("://") != std::string_view::npos || text.starts_with("//") ||
           text.starts_with("javascript:");
}

} // namespace

std::optional<std::string> external_url_in(const ir::Node& node) {
    for (const auto& [name, expr] : node.props) {
        if (expr && expr->kind == ir::ExprKind::Literal) {
            if (const auto* text = std::get_if<std::string>(&expr->literal);
                text != nullptr && is_external_url(*text)) {
                return name + "=" + *text;
            }
        }
    }
    for (const ir::ImageSourceGroup& group : node.image_sources) {
        for (const ir::ImageSourceFile& file : group.candidates) {
            if (is_external_url(file.src)) {
                return "src=" + file.src;
            }
        }
    }
    for (const ir::Node& child : node.children) {
        if (auto found = external_url_in(child)) {
            return found;
        }
    }
    for (const ir::Node* extra : {node.fallback.get(), node.item_template.get()}) {
        if (extra != nullptr) {
            if (auto found = external_url_in(*extra)) {
                return found;
            }
        }
    }
    return std::nullopt;
}

std::size_t count_ir_nodes(const ir::IrModule& module) {
    std::size_t total = 0;
    for (const ir::Component& component : module.components) {
        total += count_node(component.root);
    }
    return total;
}

} // namespace tessera::genui_spike
