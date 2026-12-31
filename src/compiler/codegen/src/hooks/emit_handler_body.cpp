// SPDX-License-Identifier: MIT

// One generated handler method (split out of emit_component.cpp at the file-size limit): the
// sync body with its trailer, the async starter pair, or the async effect coroutine.

#include "emit_async_effects.hpp"
#include "emit_behavior_options.hpp"
#include "emit_expr_actions.hpp"
#include "emit_handler_body.hpp"
#include "emit_state_set.hpp"
#include "events/emit_handler_captures.hpp"

#include <algorithm>
#include <ranges>
#include <string>

namespace tessera::compiler::codegen::internal {
namespace {

// Appends the emitted action body lines to the writer, one per line.
void write_body(CppWriter& writer, std::string_view body) {
    std::string_view rest = body;
    while (!rest.empty()) {
        const std::size_t newline = rest.find('\n');
        const std::string_view line = rest.substr(0, newline);
        if (!line.empty()) {
            writer.line(line);
        }
        if (newline == std::string_view::npos) {
            break;
        }
        rest = rest.substr(newline + 1);
    }
}

bool fail_with(std::string& error, std::string message) {
    // The same prefix `emit_component.cpp`'s `fail` adds, so an error reads identically.
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

} // namespace

bool emit_handler_statements(CppWriter& writer, const ir::Component& component,
                             const ir::Handler& handler, std::span<const ir::Param> params,
                             std::span<const ir::RecordType> records, bool has_update,
                             bool effect_owned, std::string& error) {
    std::string action_error;
    const std::optional<std::string> body =
        emit_actions(handler.actions, component, params, records, action_error);
    if (!body) {
        return fail_with(error, action_error);
    }
    // Issue #1533: an early `return;` action is a `goto` to this label, written only when the
    // body holds one, so a handler without an early return is byte-identical to before.
    const bool early_return = body->find("goto tessera_return;") != std::string::npos;
    if (needs_state_batch(handler.actions)) {
        writer.line("const tessera::ui::StateBatch tessera_batch;");
    }
    write_body(writer, *body);
    if (early_return) {
        // The label an early `return;` jumps to (issue #1533): the trailer below runs for it
        // exactly as it runs for a body that falls through. A label before a statement needs no
        // `;` because the trailer's first line is one.
        writer.line("tessera_return:");
    }
    if (has_update) {
        emit_handler_trailer(writer, component, !effect_owned);
    }
    return true;
}

bool emit_handler_method(CppWriter& writer, const ir::Component& component,
                         const ir::Handler& handler, const HandlerCaptureTable& handler_captures,
                         std::span<const ir::RecordType> records, bool has_update,
                         std::string& error) {
    if (is_async_effect_handler(component, handler.id)) {
        std::string async_error;
        if (!emit_async_handler(writer, component, handler, handler_captures, records, has_update,
                                async_error)) {
            return fail_with(error, async_error);
        }
        return true;
    }
    const std::optional<PayloadParams> params = handler_params(handler, handler_captures, records);
    if (!params) {
        return fail_with(error, "handler `" + handler.id + "` has an unsupported payload record");
    }
    const std::string name = method_name(handler.id);
    writer.open("void " + component.name + "::" + name + "(" + params->decl + ")");
    for (const std::string& param_name : params->names) {
        writer.line("(void)" + param_name + ";");
    }
    if (is_async_event_handler(component, handler)) {
        // ADR-124: the event starts the run; the steps are the `_run` coroutine.
        if (!emit_async_handler_starter(writer, component, handler, handler_captures, records)) {
            return fail_with(error,
                             "handler `" + handler.id + "` has an unsupported payload record");
        }
        writer.close("");
        writer.line("");
        std::string async_error;
        if (!emit_async_handler(writer, component, handler, handler_captures, records, has_update,
                                async_error)) {
            return fail_with(error, async_error);
        }
        return true;
    }
    // An effect body or cleanup is already inside `update_effects()`; only an ordinary
    // event/callback handler flushes the effects it woke.
    const bool effect_owned = std::ranges::any_of(component.effects, [&](const ir::Effect& effect) {
        return effect.handler == handler.id || effect.cleanup == handler.id;
    });
    if (!emit_handler_statements(writer, component, handler,
                                 handler_action_params(handler, handler_captures), records,
                                 has_update, effect_owned, error)) {
        return false;
    }
    writer.close("");
    writer.line("");
    return true;
}

} // namespace tessera::compiler::codegen::internal
