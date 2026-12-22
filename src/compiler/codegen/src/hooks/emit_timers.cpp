// SPDX-License-Identifier: MIT

#include "emit_handler_body.hpp"
#include "emit_payload_locals.hpp"
#include "emit_render_reads.hpp"
#include "emit_state_set.hpp"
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
    const std::string write = state_set_line(action.result, "tessera_clock_host->now_ms()");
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

// The values a timer callback reads that can be older than the live ones when it fires: the reads
// its effect does not list as dependencies. A listed one re-arms the timer when it changes, so its
// live value is the closure's value and needs no copy. A `useInterval` / `useTimeout` timer runs
// the callback of the latest render, whose values are the live ones.
std::vector<ir::Param> stale_reads(const ir::Action& action, const ir::Component& component,
                                   const ir::Handler& callback) {
    if (action.latest_callback) {
        return {};
    }
    std::vector<ir::Param> reads = render_reads(callback.actions, component);
    for (const ir::Effect& effect : component.effects) {
        const std::vector<std::string> ids = effect_timer_ids(component, effect);
        if (std::ranges::find(ids, action.target) == ids.end()) {
            continue;
        }
        std::erase_if(reads, [&](const ir::Param& read) {
            return std::ranges::find(effect.deps, read.name) != effect.deps.end();
        });
    }
    return reads;
}

// The callback given to the timer host. Reading only live values it calls the handler method;
// otherwise it is React's stale closure: the body, over copies taken when the effect ran.
bool emit_timer_closure(const ir::Action& action, const ir::Component& component,
                        std::span<const ir::RecordType> records, std::string& closure,
                        std::string& error) {
    const auto callback = std::ranges::find(component.handlers, action.callback, &ir::Handler::id);
    const std::vector<ir::Param> reads = callback != component.handlers.end()
                                             ? stale_reads(action, component, *callback)
                                             : std::vector<ir::Param>();
    if (reads.empty()) {
        closure = "[this] {\n" + method_name(action.callback) +
                  "(tessera::ui::Event{});\nschedule_update();\n}";
        return true;
    }
    CppWriter writer;
    if (!emit_handler_statements(writer, component, *callback, reads, records, true, false,
                                 error)) {
        return false;
    }
    closure = "[this";
    for (const ir::Param& read : reads) {
        closure += ", " + render_copy_name(read.name) + " = " + member_name(read.name);
    }
    closure += "] {\n" + writer.text + "}";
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
                       std::span<const ir::Param> params, std::span<const ir::RecordType> records,
                       std::string& body, std::string& error) {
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
    std::string closure;
    if (!emit_timer_closure(action, component, records, closure, error)) {
        return false;
    }
    const char* const arm = action.method == "interval" ? "arm_interval" : "arm_timeout";
    const char* const keep = action.keep_alive ? ", true" : "";
    body += std::string("if (auto* const tessera_timer_host = ") + kHost + ") {\n" +
            "tessera_timer_host->" + arm + "(" + member_name(action.target) +
            ", static_cast<double>(" + delay.text + "), " + closure + keep + ");\n}\n";
    return true;
}

} // namespace tessera::compiler::codegen::internal
