// SPDX-License-Identifier: MIT

#include "emit_async_effects.hpp"
#include "emit_events.hpp"
#include "emit_timers.hpp"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::compiler::codegen::internal {
namespace {

constexpr const char* kHost = "std::get<tessera::appfw::AsyncEffectHost*>(services_)";

std::string effect_id_of(const ir::Component& component, const ir::Handler& handler) {
    for (const ir::Effect& effect : component.effects) {
        if (effect.handler == handler.id) {
            return effect.id;
        }
    }
    return handler.id;
}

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

namespace {

// Walks an async handler's actions, splitting them at each step boundary (an `await`) and nesting
// the bodies of a `try`. `scope` is the locals the actions can read: the awaited results bound so
// far and the catch variable, as typed parameters for the action emitter.
class AsyncBody {
public:
    AsyncBody(CppWriter& writer, const ir::Component& component,
              std::span<const ir::RecordType> records, bool has_update, std::string& error)
        : writer_(writer),
          component_(component),
          records_(records),
          has_update_(has_update),
          error_(error) {}

    bool steps(std::span<const ir::Action> actions, std::vector<ir::Param> scope) {
        std::size_t begin = 0;
        for (std::size_t index = 0; index < actions.size(); ++index) {
            const ir::Action& action = actions[index];
            if (action.kind != ir::ActionKind::Await && action.kind != ir::ActionKind::Try) {
                continue;
            }
            if (!flush(actions.subspan(begin, index - begin), scope)) {
                return false;
            }
            begin = index + 1;
            const bool ok = action.kind == ir::ActionKind::Try ? try_block(action, scope)
                                                               : await_step(action, scope);
            if (!ok) {
                return false;
            }
        }
        return flush(actions.subspan(begin), scope);
    }

private:
    // The ordinary statements since the last step boundary, then what any handler ends with: the
    // derived values refresh and an update is requested, because the run is not inside a flush.
    bool flush(std::span<const ir::Action> actions, const std::vector<ir::Param>& scope) {
        if (actions.empty()) {
            return true;
        }
        const std::optional<std::string> body =
            emit_actions(actions, component_, scope, records_, error_);
        if (!body) {
            return false;
        }
        write_block(writer_, *body);
        if (has_update_) {
            writer_.line("apply_state();");
        }
        writer_.line("schedule_update();");
        return true;
    }

    bool await_step(const ir::Action& action, std::vector<ir::Param>& scope) {
        if (action.method == "call") {
            return await_call(action, scope);
        }
        if (!action.value) {
            error_ = "an await has no delay expression";
            return false;
        }
        const ExprEmission delay =
            emit_expr(*action.value, component_, payload_field_locals(scope));
        if (!delay.error.empty()) {
            error_ = delay.error;
            return false;
        }
        // A sleep the clock cannot honour (no time seams, a negative or non-finite delay) ends the
        // run at this step; cancellation arrives as the exception the task machinery already
        // routes to the scope, so nothing after the await runs for a cancelled run.
        writer_.line("{");
        ++writer_.indent;
        writer_.line("const auto tessera_slept = co_await tessera::runtime::delay(");
        writer_.line("    tessera_context, static_cast<double>(" + delay.text + ") / 1000.0);");
        writer_.line("if (!tessera_slept) {");
        writer_.line("    co_return;");
        writer_.line("}");
        --writer_.indent;
        writer_.line("}");
        return true;
    }

    // `await svc.method(args)`: the manifest method is a coroutine taking the run's context first,
    // so the request it starts lives in the run's cancellation unit and ends with it.
    bool await_call(const ir::Action& action, std::vector<ir::Param>& scope) {
        const ir::Service* service = nullptr;
        for (const ir::Service& candidate : component_.services) {
            if (candidate.id == action.target) {
                service = &candidate;
            }
        }
        if (service == nullptr) {
            error_ = "an await names `" + action.target + "`, which is not a requirement";
            return false;
        }
        std::string call = service->name + "()." + action.callee + "(tessera_context";
        for (const ir::ExprPtr& arg : action.args) {
            const ExprEmission value = emit_expr(*arg, component_, payload_field_locals(scope));
            if (!value.error.empty()) {
                error_ = value.error;
                return false;
            }
            call += ", " + value.text;
        }
        call += ")";
        if (action.result.empty()) {
            writer_.line("co_await " + call + ";");
            return true;
        }
        writer_.line("const auto " + action.result + " = co_await " + call + ";");
        writer_.line("(void)" + action.result + ";");
        scope.push_back(ir::Param{action.result, action.result_type});
        return true;
    }

    // `try`/`catch`/`finally`. `co_await` is not allowed in a C++ handler, so the catch only
    // records the error text; the catch body runs after it as straight-line code. A cancelled run
    // is not an error: the cancellation exception passes through and no clause runs.
    bool try_block(const ir::Action& action, const std::vector<ir::Param>& scope) {
        const std::string error_var = "tessera_error_" + std::to_string(++tries_);
        writer_.line("{");
        ++writer_.indent;
        writer_.line("std::optional<std::string> " + error_var + ";");
        writer_.line("try {");
        ++writer_.indent;
        if (!steps(action.then_actions, scope)) {
            return false;
        }
        --writer_.indent;
        writer_.line("} catch (const tessera::runtime::TaskCancelled&) {");
        writer_.line("    throw;");
        writer_.line("} catch (const std::exception& tessera_ex) {");
        writer_.line("    " + error_var + " = std::string(tessera_ex.what());");
        writer_.line("} catch (...) {");
        writer_.line("    " + error_var + " = std::string(\"unknown error\");");
        writer_.line("}");
        if (action.has_catch) {
            writer_.line("if (" + error_var + ") {");
            ++writer_.indent;
            std::vector<ir::Param> in_catch = scope;
            if (!action.result.empty()) {
                writer_.line("const std::string " + action.result + " = *" + error_var + ";");
                writer_.line("(void)" + action.result + ";");
                in_catch.push_back(ir::Param{action.result, "error"});
            }
            if (!flush(action.catch_actions, in_catch)) {
                return false;
            }
            --writer_.indent;
            writer_.line("}");
        }
        if (!flush(action.finally_actions, scope)) {
            return false;
        }
        if (!action.has_catch) {
            // No catch clause: the error goes to the host after the finally ran, and the run ends.
            writer_.line("if (" + error_var + ") {");
            writer_.line("    if (auto* const tessera_async_host = " + std::string(kHost) + ") {");
            writer_.line("        tessera_async_host->report_failure(\"" + effect_id_ + "\", *" +
                         error_var + ");");
            writer_.line("    }");
            writer_.line("    co_return;");
            writer_.line("}");
        }
        --writer_.indent;
        writer_.line("}");
        return true;
    }

public:
    void set_effect(std::string id) {
        effect_id_ = std::move(id);
    }

private:
    CppWriter& writer_;
    const ir::Component& component_;
    std::span<const ir::RecordType> records_;
    bool has_update_;
    std::string& error_;
    std::string effect_id_;
    int tries_ = 0;
};

bool awaits_a_service(std::span<const ir::Action> actions) {
    for (const ir::Action& action : actions) {
        if ((action.kind == ir::ActionKind::Await && action.method == "call") ||
            (action.kind == ir::ActionKind::Try && awaits_a_service(action.then_actions))) {
            return true;
        }
    }
    return false;
}

} // namespace

bool emit_async_handler(CppWriter& writer, const ir::Component& component,
                        const ir::Handler& handler, std::span<const ir::RecordType> records,
                        bool has_update, std::string& error) {
    writer.open("tessera::runtime::Task<void> " + component.name + "::" + method_name(handler.id) +
                "(tessera::runtime::TaskContext tessera_context)");
    // An effect with no `await` never reads its context.
    writer.line("(void)tessera_context;");
    AsyncBody body(writer, component, records, has_update, error);
    for (const ir::Effect& effect : component.effects) {
        if (effect.handler == handler.id) {
            body.set_effect(effect.id);
        }
    }
    // A service that fails is a value for the host (counted and reported), never an exception into
    // the frame loop; cancellation passes through untouched.
    const bool guarded = awaits_a_service(handler.actions);
    if (guarded) {
        writer.line("try {");
        ++writer.indent;
    }
    if (!body.steps(handler.actions, {})) {
        return false;
    }
    if (guarded) {
        --writer.indent;
        writer.line("} catch (const tessera::runtime::TaskCancelled&) {");
        writer.line("    throw;");
        writer.line("} catch (const std::exception& tessera_ex) {");
        writer.line("    if (auto* const tessera_async_host = " + std::string(kHost) + ") {");
        writer.line("        tessera_async_host->report_failure(\"" +
                    effect_id_of(component, handler) + "\", tessera_ex.what());");
        writer.line("    }");
        writer.line("}");
    }
    writer.line("co_return;");
    writer.close("");
    writer.line("");
    return true;
}

} // namespace tessera::compiler::codegen::internal
