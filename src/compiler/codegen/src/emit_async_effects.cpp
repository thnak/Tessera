// SPDX-License-Identifier: MIT

#include "emit_async_effects.hpp"
#include "emit_events.hpp"
#include "emit_timers.hpp"

#include <algorithm>
#include <string_view>

namespace tessera::compiler::codegen::internal {
namespace {

constexpr const char* kHost = "std::get<tessera::appfw::AsyncEffectHost*>(services_)";

std::string slot_name(const ir::Effect& effect) {
    return member_name(effect.id) + "async_";
}

// The lines of `text` (a generated statement block) appended to the writer.
void write_block(CppWriter& writer, std::string_view text) {
    while (!text.empty()) {
        const std::size_t newline = text.find('\n');
        const std::string_view line = text.substr(0, newline);
        if (!line.empty()) {
            writer.line(line);
        }
        if (newline == std::string_view::npos) {
            break;
        }
        text = text.substr(newline + 1);
    }
}

} // namespace

bool is_async_effect_handler(const ir::Component& component, const std::string& handler_id) {
    return std::any_of(
        component.effects.begin(), component.effects.end(),
        [&](const ir::Effect& effect) { return effect.async && effect.handler == handler_id; });
}

void emit_async_effect_fields(CppWriter& writer, const ir::Component& component) {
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
        lines.push_back(std::string("if (auto* const tessera_async_host = ") + kHost +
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

std::vector<std::string> async_start_lines(const ir::Effect& effect) {
    return {std::string("if (auto* const tessera_async_host = ") + kHost + ") {",
            "    (void)tessera_async_host->spawn(" + method_name(effect.handler) +
                "(tessera_async_host->begin(" + slot_name(effect) + ")));",
            "}"};
}

bool emit_async_handler(CppWriter& writer, const ir::Component& component,
                        const ir::Handler& handler, std::span<const ir::RecordType> records,
                        bool has_update, std::string& error) {
    writer.open("tessera::runtime::Task<void> " + component.name + "::" + method_name(handler.id) +
                "(tessera::runtime::TaskContext tessera_context)");
    // An effect with no `await` never reads its context.
    writer.line("(void)tessera_context;");
    const std::span<const ir::Action> actions(handler.actions);
    std::size_t begin = 0;
    // The ordinary statements since the last step boundary, then what any handler ends with: the
    // derived values refresh and an update is requested, because the run is not inside a flush.
    const auto flush = [&](std::size_t end) {
        if (end == begin) {
            return true;
        }
        const std::optional<std::string> body =
            emit_actions(actions.subspan(begin, end - begin), component, {}, records, error);
        if (!body) {
            return false;
        }
        write_block(writer, *body);
        if (has_update) {
            writer.line("apply_state();");
        }
        writer.line("schedule_update();");
        return true;
    };
    for (std::size_t index = 0; index < actions.size(); ++index) {
        const ir::Action& action = actions[index];
        if (action.kind != ir::ActionKind::Await) {
            continue;
        }
        if (!flush(index)) {
            return false;
        }
        begin = index + 1;
        if (!action.value) {
            error = "an await has no delay expression";
            return false;
        }
        const ExprEmission delay = emit_expr(*action.value, component, LocalBindings{});
        if (!delay.error.empty()) {
            error = delay.error;
            return false;
        }
        // A sleep the clock cannot honour (no time seams, a negative or non-finite delay) ends the
        // run at this step; cancellation arrives as the exception the task machinery already
        // routes to the scope, so nothing after the await runs for a cancelled run.
        writer.line("{");
        ++writer.indent;
        writer.line("const auto tessera_slept = co_await tessera::runtime::delay(");
        writer.line("    tessera_context, static_cast<double>(" + delay.text + ") / 1000.0);");
        writer.line("if (!tessera_slept) {");
        writer.line("    co_return;");
        writer.line("}");
        --writer.indent;
        writer.line("}");
    }
    if (!flush(actions.size())) {
        return false;
    }
    writer.line("co_return;");
    writer.close("");
    writer.line("");
    return true;
}

} // namespace tessera::compiler::codegen::internal
