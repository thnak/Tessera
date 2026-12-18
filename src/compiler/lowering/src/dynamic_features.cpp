// SPDX-License-Identifier: MIT

// ADR-140 section 1 (#1796): gather every source unit's dynamic features (parser, analysis and
// lowered-IR facts) into the module's sorted unique `dynamicFeatures` list.

#include "dynamic_features.hpp"
#include "stdlib_lowering.hpp"
#include "tessera/compiler/ir/component.hpp"
#include "tessera/compiler/ir/node.hpp"
#include "tessera/compiler/jsx/module_ast.hpp"

#include <algorithm>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

namespace ir = tessera::compiler::ir;

void add_feature(std::vector<std::string>& features, std::string_view name) {
    features.emplace_back(name);
}

void scan_node(const ir::Node& node, std::vector<std::string>& features);

void scan_expr(const ir::Expr* expr, std::vector<std::string>& features) {
    if (expr == nullptr) {
        return;
    }
    switch (expr->kind) {
    case ir::ExprKind::Call:
        if (is_stdlib_call_name(expr->id)) {
            add_feature(features, "stdlib");
        }
        break;
    case ir::ExprKind::Lambda:
    case ir::ExprKind::Invoke:
    case ir::ExprKind::ComponentRef:
        add_feature(features, "function-value");
        break;
    case ir::ExprKind::Element:
        add_feature(features, "function-value");
        break;
    default:
        break;
    }
    for (const ir::ExprPtr& operand : expr->operands) {
        scan_expr(operand.get(), features);
    }
    for (const ir::TemplatePart& part : expr->parts) {
        scan_expr(part.expr.get(), features);
    }
    for (const ir::RecordField& field : expr->fields) {
        scan_expr(field.value.get(), features);
    }
    if (expr->element) {
        scan_node(*expr->element, features);
    }
}

void scan_actions(const std::vector<ir::Action>& actions, std::vector<std::string>& features) {
    for (const ir::Action& action : actions) {
        scan_expr(action.value.get(), features);
        scan_expr(action.guard.get(), features);
        for (const ir::ExprPtr& arg : action.args) {
            scan_expr(arg.get(), features);
        }
        scan_actions(action.then_actions, features);
        scan_actions(action.else_actions, features);
        scan_actions(action.catch_actions, features);
        scan_actions(action.finally_actions, features);
    }
}

void scan_node(const ir::Node& node, std::vector<std::string>& features) {
    if (node.component_expr) {
        add_feature(features, "dynamic-component");
        scan_expr(node.component_expr.get(), features);
    }
    if (node.dynamic_expr) {
        add_feature(features, "dynamic-element");
        scan_expr(node.dynamic_expr.get(), features);
    }
    for (const ir::ExprPtr& spread : node.spread_props) {
        scan_expr(spread.get(), features);
    }
    for (const auto& [name, value] : node.props) {
        (void)name;
        scan_expr(value.get(), features);
    }
    for (const auto& [name, value] : node.style) {
        (void)name;
        scan_expr(value.get(), features);
    }
    scan_expr(node.key.get(), features);
    scan_expr(node.text.get(), features);
    scan_expr(node.condition.get(), features);
    scan_expr(node.slot_index.get(), features);
    scan_expr(node.provider_value.get(), features);
    if (node.loop) {
        scan_expr(node.loop->source.get(), features);
    }
    if (node.fallback) {
        scan_node(*node.fallback, features);
    }
    if (node.item_template) {
        scan_node(*node.item_template, features);
    }
    for (const ir::Node& child : node.children) {
        scan_node(child, features);
    }
}

void collect_static_refs(const ir::Node& node,
                         std::vector<std::pair<std::string, std::vector<std::string>>>& graph,
                         std::unordered_map<std::string, std::size_t>& index,
                         std::string_view owner) {
    if (node.kind == ir::NodeKind::Component && !node.component.empty()) {
        if (const auto found = index.find(std::string(owner)); found != index.end()) {
            graph[found->second].second.push_back(node.component);
        }
    }
    if (node.fallback) {
        collect_static_refs(*node.fallback, graph, index, owner);
    }
    if (node.item_template) {
        collect_static_refs(*node.item_template, graph, index, owner);
    }
    for (const ir::Node& child : node.children) {
        collect_static_refs(child, graph, index, owner);
    }
}

bool has_component_cycle(const LoweredModule& module) {
    std::unordered_map<std::string, std::size_t> index;
    for (std::size_t i = 0; i < module.components.size(); ++i) {
        index.emplace(module.components[i].id, i);
    }
    std::vector<std::pair<std::string, std::vector<std::string>>> graph;
    graph.reserve(module.components.size());
    for (const ir::Component& component : module.components) {
        graph.push_back({component.id, {}});
    }
    for (const ir::Component& component : module.components) {
        collect_static_refs(component.root, graph, index, component.id);
    }
    std::unordered_set<std::string> on_stack;
    std::unordered_set<std::string> done;
    const auto visit = [&](auto&& self, const std::string& id) -> bool {
        if (on_stack.contains(id)) {
            return true;
        }
        if (done.contains(id)) {
            return false;
        }
        const auto found = index.find(id);
        if (found == index.end()) {
            return false;
        }
        on_stack.insert(id);
        for (const std::string& next : graph[found->second].second) {
            if (self(self, next)) {
                return true;
            }
        }
        on_stack.erase(id);
        done.insert(id);
        return false;
    };
    for (const ir::Component& component : module.components) {
        if (visit(visit, component.id)) {
            return true;
        }
    }
    return false;
}

} // namespace

void collect_dynamic_features(LoweredModule& module, std::span<const ModuleSource> sources) {
    bool interpreted = false;
    for (const ModuleSource& source : sources) {
        if (source.module != nullptr) {
            module.dynamic_features.insert(module.dynamic_features.end(),
                                           source.module->dynamic_features.begin(),
                                           source.module->dynamic_features.end());
            interpreted = interpreted || source.module->tier == jsx::Tier::Interpreted;
        }
        if (source.analysis != nullptr) {
            module.dynamic_features.insert(module.dynamic_features.end(),
                                           source.analysis->dynamic_features.begin(),
                                           source.analysis->dynamic_features.end());
        }
    }
    if (interpreted) {
        for (const ir::Component& component : module.components) {
            scan_node(component.root, module.dynamic_features);
            for (const ir::Handler& handler : component.handlers) {
                scan_actions(handler.actions, module.dynamic_features);
            }
            for (const ir::State& state : component.state) {
                scan_expr(state.initial.get(), module.dynamic_features);
            }
            for (const ir::Prop& prop : component.props) {
                scan_expr(prop.default_value.get(), module.dynamic_features);
            }
        }
        if (has_component_cycle(module)) {
            add_feature(module.dynamic_features, "recursive-component");
        }
    }
    std::sort(module.dynamic_features.begin(), module.dynamic_features.end());
    module.dynamic_features.erase(
        std::unique(module.dynamic_features.begin(), module.dynamic_features.end()),
        module.dynamic_features.end());
}

} // namespace tessera::compiler::lowering::internal
