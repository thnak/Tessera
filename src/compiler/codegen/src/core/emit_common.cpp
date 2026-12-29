// SPDX-License-Identifier: MIT

#include "emit_common.hpp"

#include <algorithm>
#include <charconv>

namespace tessera::compiler::codegen::internal {
namespace {

constexpr int kMaxCompositionDepth = 32;

bool node_tree_observes(const ir::Node& node, const ir::IrModule& module, int depth) {
    if (node.kind == ir::NodeKind::Component) {
        // The host node of an owned instance: its own events are callback props, never scene
        // events, so only the instantiated component can observe.
        const ir::Component* target = find_component(module, node.component);
        if (target != nullptr && component_observes(*target, module, depth + 1)) {
            return true;
        }
    } else if (node.events.count("onSizeChange") != 0) {
        return true;
    }
    for (const ir::Node& child : node.children) {
        if (node_tree_observes(child, module, depth)) {
            return true;
        }
    }
    return node.item_template && node_tree_observes(*node.item_template, module, depth);
}

} // namespace

bool component_observes(const ir::Component& component, const ir::IrModule& module, int depth) {
    return depth <= kMaxCompositionDepth && node_tree_observes(component.root, module, depth);
}

const ir::RecordType* find_record_type(const ir::IrModule& module, std::string_view name) {
    for (const ir::RecordType& record : module.types) {
        if (record.name == name) {
            return &record;
        }
    }
    return nullptr;
}

const ir::Component* find_module_component(const ir::IrModule& module, std::string_view id) {
    return find_component(module, id);
}

const ir::Component* find_component(const ir::IrModule& module, std::string_view id) {
    for (const ir::Component& component : module.components) {
        if (component.id == id) {
            return &component;
        }
    }
    return nullptr;
}

bool reads_prop(const ir::Expr& expr) {
    if (expr.kind == ir::ExprKind::Ref && expr.id.starts_with("prop::")) {
        return true;
    }
    // ADR-066 item 3: a spread update's base is a ref id, not an operand: `{ ...props.size, w: 1 }`
    // reads the prop, so the state re-seeds from it exactly as a written `props.size` would.
    if (expr.kind == ir::ExprKind::RecordUpdate && expr.id.starts_with("prop::")) {
        return true;
    }
    for (const ir::ExprPtr& operand : expr.operands) {
        if (operand && reads_prop(*operand)) {
            return true;
        }
    }
    for (const ir::TemplatePart& part : expr.parts) {
        if (part.expr && reads_prop(*part.expr)) {
            return true;
        }
    }
    for (const ir::RecordField& field : expr.fields) {
        if (field.value && reads_prop(*field.value)) {
            return true;
        }
    }
    return false;
}

std::string state_seeded_name(std::string_view id) {
    return member_name(id) + "seeded_";
}

std::optional<std::string_view> literal_string(const ir::Expr* expr) {
    if (expr == nullptr || expr->kind != ir::ExprKind::Literal) {
        return std::nullopt;
    }
    if (const auto* text = std::get_if<std::string>(&expr->literal)) {
        return std::string_view(*text);
    }
    return std::nullopt;
}

std::optional<std::uint64_t> parse_automation_id(std::string_view text) {
    if (text.empty()) {
        return std::nullopt;
    }
    std::uint64_t value = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
        return std::nullopt;
    }
    return value;
}

std::string instance_member(unsigned ordinal) {
    return "child_" + std::to_string(ordinal) + "_";
}

// The accessor/reserved names a generated member already uses.
bool reserved_member(std::string_view name) {
    static constexpr std::string_view kReserved[] = {"build",
                                                     "mount",
                                                     "update",
                                                     "unmount",
                                                     "apply_state",
                                                     "update_effects",
                                                     "snapshot_state",
                                                     "schedule_update",
                                                     "attach_scheduler",
                                                     "detach_scheduler",
                                                     "flush_update",
                                                     "note_dirty",
                                                     "mark_all_dirty"};
    return std::find(std::begin(kReserved), std::end(kReserved), name) != std::end(kReserved);
}

std::string slot_ident(std::string_view name) {
    return name.empty() ? std::string("slot") : "slot_" + std::string(name);
}

std::string slot_entries_count(const ir::Expr& expr, const ir::Component& component) {
    if (expr.kind != ir::ExprKind::Ref || expr.id.rfind("prop::", 0) != 0) {
        return {};
    }
    for (const ir::Prop& prop : component.props) {
        if ("prop::" + prop.name == expr.id && prop.type == "list<element>") {
            return slot_ident(prop.name) + "_entries_";
        }
    }
    return {};
}

bool observes_size(const ir::Component& component, const ir::IrModule& module) {
    return component_observes(component, module, 0);
}

const LocalBinding* find_local(const LocalBindings& locals, std::string_view id) {
    for (const LocalBinding& local : locals) {
        if (local.name == id) {
            return &local;
        }
    }
    return nullptr;
}

bool fail_unsupported(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

bool loops_over_record_rows(const ir::Node& node, const ir::IrModule& module) {
    const ir::Expr* source = node.loop ? node.loop->source.get() : nullptr;
    while (source != nullptr && !source->operands.empty() &&
           (source->kind == ir::ExprKind::ListFilter || source->kind == ir::ExprKind::ListSlice)) {
        source = source->operands.front().get();
    }
    if (source != nullptr &&
        find_record_type(module, ir::constant_list_element(*source)) != nullptr) {
        return true;
    }
    return std::ranges::any_of(node.children, [&](const ir::Node& child) {
        return loops_over_record_rows(child, module);
    });
}

std::string_view innermost_record_name(std::string_view ir_type) {
    for (const std::string_view wrapper : {"list<", "optional<"}) {
        if (ir_type.size() > wrapper.size() + 1 && ir_type.rfind(wrapper, 0) == 0 &&
            ir_type.back() == '>') {
            return innermost_record_name(
                ir_type.substr(wrapper.size(), ir_type.size() - wrapper.size() - 1));
        }
    }
    return ir_type;
}

namespace {

void collect_from_actions(const std::vector<ir::Action>& actions, std::vector<std::string>& out) {
    for (const ir::Action& action : actions) {
        if (action.kind == ir::ActionKind::Await && action.method == "fetch" &&
            action.item == "json") {
            out.push_back(action.result_type);
        }
        ir::for_each_child_list(
            action, [&](const std::vector<ir::Action>& list) { collect_from_actions(list, out); });
    }
}

} // namespace

void collect_fetch_types(const ir::Component& component, std::vector<std::string>& out) {
    for (const ir::Handler& handler : component.handlers) {
        collect_from_actions(handler.actions, out);
    }
}

} // namespace tessera::compiler::codegen::internal
