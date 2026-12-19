// SPDX-License-Identifier: MIT

#include "core/emit_common.hpp"
#include "emit_composition_graph.hpp"

#include <algorithm>
#include <iterator>
#include <utility>

namespace tessera::compiler::codegen::internal {
namespace {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

void collect_edge_targets(const ir::Node& node, std::vector<std::string>& edges) {
    if (node.kind == ir::NodeKind::Component) {
        edges.push_back(node.component);
    }
    for (const ir::Node& child : node.children) {
        collect_edge_targets(child, edges);
    }
    if (node.fallback) {
        collect_edge_targets(*node.fallback, edges);
    }
    if (node.item_template) {
        collect_edge_targets(*node.item_template, edges);
    }
}

} // namespace

void collect_include_names(const ir::IrModule& module, const ir::Node& node,
                           std::vector<std::string>& names) {
    if (node.kind == ir::NodeKind::Component) {
        const ir::Component* target = find_module_component(module, node.component);
        if (target != nullptr && target->name != "") {
            names.push_back(target->name);
        }
    }
    for (const ir::Node& child : node.children) {
        collect_include_names(module, child, names);
    }
    if (node.fallback) {
        collect_include_names(module, *node.fallback, names);
    }
    if (node.item_template) {
        collect_include_names(module, *node.item_template, names);
    }
}

bool visit_reference(const ir::IrModule& module, std::size_t index, std::vector<int>& color,
                     std::string& error) {
    constexpr int kOnStack = 1;
    constexpr int kDone = 2;
    int& state = color[index];
    if (state == kOnStack) {
        return fail(error, "component reference cycle: `" + module.components[index].id +
                               "` reaches itself; the IR validator rejects it (TESSERA_IR_CYCLE)");
    }
    if (state == kDone) {
        return true;
    }
    state = kOnStack;
    std::vector<std::string> edges;
    collect_edge_targets(module.components[index].root, edges);
    for (const std::string& edge : edges) {
        const auto found =
            std::find_if(module.components.begin(), module.components.end(),
                         [&](const ir::Component& component) { return component.id == edge; });
        if (found == module.components.end()) {
            return fail(error, "a component instance names unknown component `" + edge + "`");
        }
        const std::size_t next =
            static_cast<std::size_t>(std::distance(module.components.begin(), found));
        if (!visit_reference(module, next, color, error)) {
            return false;
        }
    }
    state = kDone;
    return true;
}

} // namespace tessera::compiler::codegen::internal
