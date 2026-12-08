// SPDX-License-Identifier: MIT

#include "emit_events.hpp"
#include "emit_timers.hpp"

#include <algorithm>

namespace tessera::compiler::codegen::internal {
namespace {

constexpr const char* kHost = "std::get<tessera::appfw::TimerHost*>(services_)";

void collect(const std::vector<ir::Action>& actions, std::vector<std::string>& ids) {
    for (const ir::Action& action : actions) {
        if (action.kind == ir::ActionKind::StartTimer &&
            std::find(ids.begin(), ids.end(), action.target) == ids.end()) {
            ids.push_back(action.target);
        }
        collect(action.then_actions, ids);
        collect(action.else_actions, ids);
    }
}

} // namespace

std::vector<std::string> effect_timer_ids(const ir::Component& component,
                                          const ir::Effect& effect) {
    std::vector<std::string> ids;
    for (const ir::Handler& handler : component.handlers) {
        if (handler.id == effect.handler) {
            collect(handler.actions, ids);
        }
    }
    return ids;
}

bool uses_timers(const ir::Component& component) {
    return std::any_of(
        component.effects.begin(), component.effects.end(),
        [&](const ir::Effect& effect) { return !effect_timer_ids(component, effect).empty(); });
}

void emit_timer_fields(CppWriter& writer, const ir::Component& component) {
    for (const ir::Effect& effect : component.effects) {
        for (const std::string& id : effect_timer_ids(component, effect)) {
            writer.line("// `" + id + "`: a timer of `" + effect.id + "` (ADR-104).");
            writer.line("tessera::appfw::TimerSlot " + member_name(id) + ";");
        }
    }
}

std::vector<std::string> timer_disarm_lines(const ir::Component& component,
                                            const ir::Effect& effect) {
    std::vector<std::string> lines;
    for (const std::string& id : effect_timer_ids(component, effect)) {
        lines.push_back(std::string("if (auto* const tessera_timer_host = ") + kHost +
                        ") { tessera_timer_host->disarm(" + member_name(id) + "); }");
    }
    return lines;
}

void emit_effect_teardown(CppWriter& writer, const std::string& condition, const std::string& state,
                          const std::string& cleanup, const std::vector<std::string>& disarms) {
    writer.line("if (" + condition + ") {");
    ++writer.indent;
    if (!cleanup.empty()) {
        writer.line(cleanup);
    }
    for (const std::string& disarm : disarms) {
        writer.line(disarm);
    }
    writer.line("tessera::ui::effect_mark_cleaned(" + state + ");");
    --writer.indent;
    writer.line("}");
}

bool emit_timer_action(const ir::Action& action, const ir::Component& component,
                       std::span<const ir::Param> params, std::string& body, std::string& error) {
    if (action.kind == ir::ActionKind::ClearTimer) {
        body += std::string("if (auto* const tessera_timer_host = ") + kHost +
                ") { tessera_timer_host->disarm(" + member_name(action.target) + "); }\n";
        return true;
    }
    if (!action.value) {
        error = "a timer start has no delay expression";
        return false;
    }
    const ExprEmission delay = emit_expr(*action.value, component, payload_field_locals(params));
    if (!delay.error.empty()) {
        error = delay.error;
        return false;
    }
    const char* const arm = action.method == "interval" ? "arm_interval" : "arm_timeout";
    body += std::string("if (auto* const tessera_timer_host = ") + kHost + ") {\n" +
            "tessera_timer_host->" + arm + "(" + member_name(action.target) +
            ", static_cast<double>(" + delay.text + "), [this] {\n" + method_name(action.callback) +
            "(tessera::ui::Event{});\nschedule_update();\n});\n}\n";
    return true;
}

} // namespace tessera::compiler::codegen::internal
