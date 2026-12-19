// SPDX-License-Identifier: MIT

#include "emit_payload_locals.hpp"
#include "emit_timers.hpp"
#include "events/emit_events.hpp"
#include "expr/emit_expr.hpp"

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

// Issue #1611: the `now` clock of `useNow(ms)`. The cell gets the host clock when the effect runs
// and then on every tick; a period of at most 0 reads once and leaves the slot disarmed, so a
// paused clock costs no queue entry and the loop parks. A tick writes the cell and asks for an
// update; nothing is allocated per tick (the callback is copied into the queue once per arm).
bool emit_clock_action(const ir::Action& action, const std::string& period, std::string& body,
                       std::string& error) {
    const char* const keep = action.keep_alive ? ", true" : "";
    if (action.result.rfind(kStatePrefix, 0) != 0) {
        error = "a `now` timer names `" + action.result + "`, which is not a state cell";
        return false;
    }
    const std::string cell = member_name(action.result);
    const std::string slot = member_name(action.target);
    const std::string write =
        cell + " = tessera_clock_host->now_ms();\ndirty_.set(kBit_" + cell + ");\n";
    body += std::string("if (auto* const tessera_clock_host = ") + kHost + ") {\n" + write +
            "if (const double tessera_period = static_cast<double>(" + period +
            "); tessera_period > 0.0) {\n" + "tessera_clock_host->arm_interval(" + slot +
            ", tessera_period, [this] {\n" + "if (auto* const tessera_clock_host = " + kHost +
            ") {\n" + write + "}\nschedule_update();\n}" + keep +
            ");\n} else {\n"
            "tessera_clock_host->disarm(" +
            slot + ");\n}\n}\n";
    return true;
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
    if (action.method == "now") {
        return emit_clock_action(action, delay.text, body, error);
    }
    const char* const arm = action.method == "interval" ? "arm_interval" : "arm_timeout";
    const char* const keep = action.keep_alive ? ", true" : "";
    body += std::string("if (auto* const tessera_timer_host = ") + kHost + ") {\n" +
            "tessera_timer_host->" + arm + "(" + member_name(action.target) +
            ", static_cast<double>(" + delay.text + "), [this] {\n" + method_name(action.callback) +
            "(tessera::ui::Event{});\nschedule_update();\n}" + keep + ");\n}\n";
    return true;
}

} // namespace tessera::compiler::codegen::internal
