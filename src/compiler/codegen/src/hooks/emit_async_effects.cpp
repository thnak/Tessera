// SPDX-License-Identifier: MIT

#include "emit_async_effects.hpp"
#include "emit_async_join.hpp"
#include "emit_expr_actions.hpp"
#include "emit_payload_locals.hpp"
#include "emit_timers.hpp"
#include "events/emit_events.hpp"
#include "expr/emit_expr.hpp"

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

// ADR-124 decision 12: a handler replaces its own in-flight run only when every service method it
// awaits is declared idempotent; one non-idempotent step makes a second start ignored instead.
bool replaces_run(const std::vector<ir::Action>& actions) {
    for (const ir::Action& action : actions) {
        if (action.kind == ir::ActionKind::Await &&
            (action.method == "call" || action.method == "task") && !action.idempotent) {
            return false;
        }
        bool all = true;
        ir::for_each_child_list(
            action, [&](const std::vector<ir::Action>& list) { all = all && replaces_run(list); });
        if (!all) {
            return false;
        }
    }
    return true;
}

std::string handler_slot_name(const ir::Handler& handler) {
    return member_name(handler.id) + "async_";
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

void emit_async_run_declaration(CppWriter& writer, const ir::Component& component,
                                const ir::Handler& handler) {
    if (is_async_event_handler(component, handler)) {
        writer.line("tessera::runtime::Task<void> " + method_name(handler.id) +
                    "_run(tessera::runtime::TaskContext tessera_context, std::uint32_t "
                    "tessera_generation);");
    }
}

bool has_async_handlers(const ir::Component& component) {
    return std::ranges::any_of(component.handlers, [&](const ir::Handler& handler) {
        return is_async_event_handler(component, handler);
    });
}

void emit_async_handler_cancels(CppWriter& writer, const ir::Component& component) {
    for (const ir::Handler& handler : component.handlers) {
        if (is_async_event_handler(component, handler)) {
            writer.line(std::string("if (auto* const tessera_async_host = ") + kHost +
                        ") { tessera_async_host->cancel(" + handler_slot_name(handler) + "); }");
        }
    }
}

void emit_async_handler_starter(CppWriter& writer, const ir::Component& component,
                                const ir::Handler& handler) {
    const std::string slot = handler_slot_name(handler);
    const std::string run = method_name(handler.id) + "_run";
    writer.line(std::string("auto* const tessera_async_host = ") + kHost + ";");
    writer.line("if (tessera_async_host == nullptr) {");
    writer.line("    return;");
    writer.line("}");
    if (!replaces_run(handler.actions)) {
        writer.line("// ADR-124 decision 12: a non-idempotent call is not replaced while it runs.");
        writer.line("if (tessera::appfw::AsyncEffectHost::busy(" + slot + ")) {");
        writer.line("    tessera_async_host->note_ignored();");
        writer.line("    return;");
        writer.line("}");
    }
    writer.line("const tessera::runtime::TaskContext tessera_context = tessera_async_host->begin(" +
                slot + ");");
    writer.line("const std::uint32_t tessera_generation = " + slot + ".generation;");
    writer.line("if (!tessera_async_host->spawn(" + run +
                "(tessera_context, tessera_generation))) {");
    writer.line("    tessera_async_host->refuse(" + slot + ", \"" + handler.id + "\");");
    writer.line("}");
    (void)component;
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
              std::span<const ir::RecordType> records, bool has_update, std::string& error,
              std::string finish_line)
        : finish_line_(std::move(finish_line)),
          writer_(writer),
          component_(component),
          records_(records),
          has_update_(has_update),
          error_(error) {}

    bool steps(std::span<const ir::Action> actions, std::vector<ir::Param> scope) {
        // Issue #1533: a loop jump or an early return in an async body would strand the step
        // split (a `break` has no loop here, a `return` would skip the slot finish), so the
        // rejection is named here as a backstop to the validator and the lowering.
        for (const ir::Action& action : actions) {
            if (action.kind == ir::ActionKind::Break || action.kind == ir::ActionKind::Continue ||
                action.kind == ir::ActionKind::Return) {
                error_ = "a `break`/`continue`/`return` action cannot cross an async step "
                         "boundary (issue #1533)";
                return false;
            }
        }
        std::size_t begin = 0;
        for (std::size_t index = 0; index < actions.size(); ++index) {
            const ir::Action& action = actions[index];
            if (action.kind != ir::ActionKind::Await && action.kind != ir::ActionKind::Try &&
                action.kind != ir::ActionKind::Join) {
                continue;
            }
            if (!flush(actions.subspan(begin, index - begin), scope)) {
                return false;
            }
            begin = index + 1;
            const bool ok = action.kind == ir::ActionKind::Try    ? try_block(action, scope)
                            : action.kind == ir::ActionKind::Join ? join_step(action, scope)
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
        if (action.method == "task") {
            return await_task(action, scope);
        }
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
        finish_and_return();
        writer_.line("}");
        --writer_.indent;
        writer_.line("}");
        return true;
    }

    // `await svc.method(args)`: the manifest method is a coroutine taking the run's context first,
    // so the request it starts lives in the run's cancellation unit and ends with it.
    // The call expression of an awaited service call, created with the context expression
    // `context`.
    bool call_text(const ir::Action& action, const std::string& context,
                   const std::vector<ir::Param>& scope, std::string& call) {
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
        call = service->name + "()." + action.callee + "(" + context;
        for (const ir::ExprPtr& arg : action.args) {
            const ExprEmission value = emit_expr(*arg, component_, payload_field_locals(scope));
            if (!value.error.empty()) {
                error_ = value.error;
                return false;
            }
            call += ", " + value.text;
        }
        call += ")";
        return true;
    }

    // ADR-124 slice 6: `Promise.all/race/allSettled` is one step (emit_async_join.cpp).
    bool join_step(const ir::Action& action, std::vector<ir::Param>& scope) {
        const std::vector<ir::Param> before = scope;
        return emit_join_step(
            writer_, action, ++joins_,
            [&](const ir::Action& child, const std::string& context, std::string& out) {
                return call_text(child, context, before, out);
            },
            scope, error_);
    }

    bool await_call(const ir::Action& action, std::vector<ir::Param>& scope) {
        std::string call;
        if (!call_text(action, "tessera_context", scope, call)) {
            return false;
        }
        if (action.result.empty()) {
            writer_.line("co_await " + call + ";");
            return true;
        }
        writer_.line(awaited_local(action.result_type, action.result, "co_await " + call));
        writer_.line("(void)" + action.result + ";");
        scope.push_back(ir::Param{action.result, action.result_type});
        return true;
    }

    // Issue #1524: `await pending`, where `pending` is the `Task<T>` local an earlier
    // `CreateTask` action declared in the coroutine. Moving the local consumes it (a Task is
    // single-consumer).
    bool await_task(const ir::Action& action, std::vector<ir::Param>& scope) {
        if (action.target.empty()) {
            error_ = "an await of a task names no task local";
            return false;
        }
        const std::string awaited = "co_await std::move(" + action.target + ")";
        if (action.result.empty()) {
            writer_.line(awaited + ";");
            return true;
        }
        writer_.line(awaited_local(action.result_type, action.result, awaited));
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
            finish_and_return();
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

    // The end of a run: an async event handler frees its slot first (ADR-124), then returns.
    void finish_and_return() {
        if (!finish_line_.empty()) {
            writer_.line("    " + finish_line_);
        }
        writer_.line("    co_return;");
    }

private:
    std::string finish_line_;
    CppWriter& writer_;
    const ir::Component& component_;
    std::span<const ir::RecordType> records_;
    bool has_update_;
    std::string& error_;
    std::string effect_id_;
    int tries_ = 0;
    int joins_ = 0;
};

bool awaits_a_service(std::span<const ir::Action> actions) {
    for (const ir::Action& action : actions) {
        if ((action.kind == ir::ActionKind::Await &&
             (action.method == "call" || action.method == "task")) ||
            action.kind == ir::ActionKind::Join ||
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
    const bool event_handler = is_async_event_handler(component, handler);
    // An async event handler's body is the `_run` coroutine the starter spawns; it also takes the
    // generation of its run, which frees the slot when the run ends (ADR-124).
    writer.open("tessera::runtime::Task<void> " + component.name + "::" + method_name(handler.id) +
                (event_handler ? "_run(tessera::runtime::TaskContext tessera_context, "
                                 "std::uint32_t tessera_generation)"
                               : "(tessera::runtime::TaskContext tessera_context)"));
    // An effect with no `await` never reads its context.
    writer.line("(void)tessera_context;");
    const std::string finish_line =
        event_handler ? std::string("if (auto* const tessera_async_host = ") + kHost +
                            ") { tessera_async_host->finish(" + handler_slot_name(handler) +
                            ", tessera_generation); }"
                      : std::string();
    if (event_handler) {
        writer.line("(void)tessera_generation;");
    }
    AsyncBody body(writer, component, records, has_update, error, finish_line);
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
    if (!finish_line.empty()) {
        writer.line(finish_line);
    }
    writer.line("co_return;");
    writer.close("");
    writer.line("");
    return true;
}

} // namespace tessera::compiler::codegen::internal
