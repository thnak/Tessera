// SPDX-License-Identifier: MIT

// The run slots of async handlers and effects: their fields, and the code that starts, replaces and
// cancels a run (ADR-104, ADR-124). The coroutine bodies are emit_async_effects.cpp.

#include "emit_async_effects.hpp"
#include "emit_async_params.hpp"
#include "emit_async_slots.hpp"
#include "emit_render_reads.hpp"
#include "emit_timers.hpp"
#include "events/emit_events.hpp"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

std::string slot_name(const ir::Effect& effect) {
    return member_name(effect.id) + "async_";
}

} // namespace

bool is_async_event_handler(const ir::Component& component, const ir::Handler& handler) {
    return handler.async && !is_async_effect_handler(component, handler.id);
}

bool is_async_effect_handler(const ir::Component& component, const std::string& handler_id) {
    return std::any_of(
        component.effects.begin(), component.effects.end(),
        [&](const ir::Effect& effect) { return effect.async && effect.handler == handler_id; });
}

std::string async_run_signature(const ir::Component& component, const ir::Handler& handler,
                                const HandlerCaptureTable& captures,
                                std::span<const ir::RecordType> records) {
    std::string signature = method_name(handler.id);
    if (is_async_event_handler(component, handler)) {
        // A payload with no C++ form already failed the handler's own declaration.
        const std::optional<AsyncRunParams> params = async_run_params(handler, captures, records);
        signature += "_run(tessera::runtime::TaskContext tessera_context, std::uint32_t "
                     "tessera_generation";
        signature += params ? params->decl : std::string();
    } else {
        signature += "(tessera::runtime::TaskContext tessera_context";
    }
    return signature + render_copy_params(render_reads(handler.actions, component), records) + ")";
}

bool has_async_handlers(const ir::Component& component) {
    return std::ranges::any_of(component.handlers, [&](const ir::Handler& handler) {
        return is_async_event_handler(component, handler);
    });
}

std::string handler_slot_name(const ir::Handler& handler) {
    return member_name(handler.id) + "async_";
}

void emit_async_handler_cancels(CppWriter& writer, const ir::Component& component) {
    for (const ir::Handler& handler : component.handlers) {
        if (is_async_event_handler(component, handler)) {
            writer.line(std::string("if (auto* const tessera_async_host = ") + kAsyncHost +
                        ") { tessera_async_host->cancel(" + handler_slot_name(handler) + "); }");
        }
    }
}

bool emit_async_handler_starter(CppWriter& writer, const ir::Component& component,
                                const ir::Handler& handler, const HandlerCaptureTable& captures,
                                std::span<const ir::RecordType> records) {
    const std::optional<AsyncRunParams> params = async_run_params(handler, captures, records);
    if (!params) {
        return false;
    }
    const std::string slot = handler_slot_name(handler);
    const std::string run = method_name(handler.id) + "_run";
    writer.line(std::string("auto* const tessera_async_host = ") + kAsyncHost + ";");
    writer.line("if (tessera_async_host == nullptr) {");
    writer.line("    return;");
    writer.line("}");
    if (!ir::replaces_running_run(handler.actions)) {
        writer.line("// ADR-124 decision 12: a non-idempotent call is not replaced while it runs.");
        writer.line("if (tessera::appfw::AsyncEffectHost::busy(" + slot + ")) {");
        writer.line("    tessera_async_host->note_ignored();");
        writer.line("    return;");
        writer.line("}");
    }
    writer.line("const tessera::runtime::TaskContext tessera_context = tessera_async_host->begin(" +
                slot + ");");
    writer.line("const std::uint32_t tessera_generation = " + slot + ".generation;");
    writer.line("if (!tessera_async_host->spawn(" + run + "(tessera_context, tessera_generation" +
                params->args + render_copy_args(render_reads(handler.actions, component)) +
                "))) {");
    writer.line("    tessera_async_host->refuse(" + slot + ", \"" + handler.id + "\");");
    writer.line("}");
    return true;
}

void emit_async_effect_fields(CppWriter& writer, const ir::Component& component) {
    for (const ir::Handler& handler : component.handlers) {
        if (is_async_event_handler(component, handler)) {
            writer.line("// `" + handler.id + "`: the run of an async handler or chain (ADR-124).");
            writer.line("tessera::appfw::AsyncEffectSlot " + handler_slot_name(handler) + ";");
        }
    }
    for (const ir::Effect& effect : component.effects) {
        if (effect.async) {
            writer.line("// `" + effect.id + "`: the run of an async effect (ADR-104).");
            writer.line("tessera::appfw::AsyncEffectSlot " + slot_name(effect) + ";");
        }
    }
}

std::vector<std::string> async_cancel_lines(const ir::Component& /*component*/,
                                            const ir::Effect& effect) {
    std::vector<std::string> lines;
    if (effect.async) {
        lines.push_back(std::string("if (auto* const tessera_async_host = ") + kAsyncHost +
                        ") { tessera_async_host->cancel(" + slot_name(effect) + "); }");
    }
    return lines;
}

std::vector<std::string> effect_teardown_lines(const ir::Component& component,
                                               const ir::Effect& effect) {
    std::vector<std::string> lines = timer_disarm_lines(component, effect);
    for (std::string& line : async_cancel_lines(component, effect)) {
        lines.push_back(std::move(line));
    }
    return lines;
}

std::vector<std::string> async_start_lines(const ir::Component& component,
                                           const ir::Effect& effect) {
    std::string copies;
    for (const ir::Handler& handler : component.handlers) {
        if (handler.id == effect.handler) {
            copies = render_copy_args(render_reads(handler.actions, component));
        }
    }
    return {std::string("if (auto* const tessera_async_host = ") + kAsyncHost + ") {",
            "    (void)tessera_async_host->spawn(" + method_name(effect.handler) +
                "(tessera_async_host->begin(" + slot_name(effect) + ")" + copies + "));",
            "}"};
}

} // namespace tessera::compiler::codegen::internal
