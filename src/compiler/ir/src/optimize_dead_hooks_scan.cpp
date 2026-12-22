// SPDX-License-Identifier: MIT

// Expression, action and node reference scans for the `dead-hooks` pass (issue #1559 item 4).

#include "optimize_dead_hooks_scan.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::ir::optimize::internal {
namespace {

bool starts_with(std::string_view text, std::string_view prefix) {
    return text.substr(0, prefix.size()) == prefix;
}

// The cell id of a possibly dotted reference (`state::form.name` -> `state::form`).
std::string state_base(std::string_view id) {
    const std::size_t dot = id.find('.');
    return std::string(id.substr(0, dot));
}

void add_state_read(std::string_view id, ScanSink sink) {
    if (sink.state_reads == nullptr || !starts_with(id, "state::")) {
        return;
    }
    sink.state_reads->insert(state_base(id));
}

void add_state_pin(std::string_view id, ScanSink sink) {
    if (sink.state_pins == nullptr || !starts_with(id, "state::")) {
        return;
    }
    sink.state_pins->insert(state_base(id));
}

void add_ref(std::unordered_set<std::string>* out, const std::string& id) {
    if (out != nullptr && !id.empty()) {
        out->insert(id);
    }
}

void scan_node_into(const Node& node, ScanSink sink);

void scan_expr_into(const Expr& expr, ScanSink sink) {
    switch (expr.kind) {
    case ExprKind::Ref:
        add_state_read(expr.id, sink);
        break;
    case ExprKind::HandlerRef:
        add_ref(sink.handler_refs, expr.id);
        break;
    case ExprKind::RecordUpdate:
        add_state_read(expr.id, sink);
        break;
    default:
        break;
    }
    for (const ExprPtr& operand : expr.operands) {
        if (operand) {
            scan_expr_into(*operand, sink);
        }
    }
    for (const TemplatePart& part : expr.parts) {
        if (part.expr) {
            scan_expr_into(*part.expr, sink);
        }
    }
    for (const RecordField& field : expr.fields) {
        if (field.value) {
            scan_expr_into(*field.value, sink);
        }
    }
    if (expr.element) {
        scan_node_into(*expr.element, sink);
    }
}

void scan_node_into(const Node& node, ScanSink sink) {
    for (const auto& [name, value] : node.props) {
        (void)name;
        if (value) {
            scan_expr_into(*value, sink);
        }
    }
    for (const auto& [name, value] : node.style) {
        (void)name;
        if (value) {
            scan_expr_into(*value, sink);
        }
    }
    for (const auto& [name, handler] : node.events) {
        (void)name;
        add_ref(sink.handler_refs, handler);
    }
    if (node.key) {
        scan_expr_into(*node.key, sink);
    }
    if (node.text) {
        scan_expr_into(*node.text, sink);
    }
    if (node.condition) {
        scan_expr_into(*node.condition, sink);
    }
    if (node.slot_index) {
        scan_expr_into(*node.slot_index, sink);
    }
    if (node.provider_value) {
        scan_expr_into(*node.provider_value, sink);
    }
    if (node.component_expr) {
        scan_expr_into(*node.component_expr, sink);
    }
    if (node.dynamic_expr) {
        scan_expr_into(*node.dynamic_expr, sink);
    }
    for (const ExprPtr& spread : node.spread_props) {
        if (spread) {
            scan_expr_into(*spread, sink);
        }
    }
    if (node.loop && node.loop->source) {
        scan_expr_into(*node.loop->source, sink);
    }
    for (const Node& child : node.children) {
        scan_node_into(child, sink);
    }
    if (node.fallback) {
        scan_node_into(*node.fallback, sink);
    }
    if (node.item_template) {
        scan_node_into(*node.item_template, sink);
    }
}

void scan_action_into(const Action& action, ScanSink sink) {
    if (action.guard) {
        scan_expr_into(*action.guard, sink);
    }
    if (action.value) {
        scan_expr_into(*action.value, sink);
    }
    for (const ExprPtr& arg : action.args) {
        if (arg) {
            scan_expr_into(*arg, sink);
        }
    }
    add_ref(sink.handler_refs, action.on_complete);
    add_ref(sink.handler_refs, action.callback);
    if (action.kind == ActionKind::Mutate) {
        add_ref(sink.mutation_refs, action.target);
    } else if (action.kind == ActionKind::Dispatch) {
        add_state_pin(action.target, sink);
    } else if (action.kind == ActionKind::StartTimer && action.method == "now") {
        add_state_pin(action.result, sink);
    } else if (action.kind == ActionKind::Set && !action.item.empty()) {
        // A functional updater reads the cell through its parameter.
        add_state_read(action.target, sink);
    }
    for_each_child_list(action, [&](const std::vector<Action>& list) {
        for (const Action& nested : list) {
            scan_action_into(nested, sink);
        }
    });
}

void scan_actions_into(const std::vector<Action>& actions, ScanSink sink) {
    for (const Action& action : actions) {
        scan_action_into(action, sink);
    }
}

} // namespace

void scan_expr(const Expr* expr, ScanSink sink) {
    if (expr != nullptr) {
        scan_expr_into(*expr, sink);
    }
}

void scan_actions(const std::vector<Action>& actions, ScanSink sink) {
    scan_actions_into(actions, sink);
}

void scan_node(const Node& node, ScanSink sink) {
    scan_node_into(node, sink);
}

} // namespace tessera::compiler::ir::optimize::internal
