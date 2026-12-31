// SPDX-License-Identifier: MIT

#include "emit_async_effects.hpp"
#include "emit_async_fetch.hpp"
#include "emit_async_join.hpp"
#include "emit_async_slots.hpp"
#include "emit_async_stale.hpp"
#include "emit_expr_actions.hpp"
#include "emit_payload_locals.hpp"
#include "emit_render_reads.hpp"
#include "emit_state_set.hpp"
#include "events/emit_events.hpp"
#include "expr/emit_expr.hpp"
#include "tessera/compiler/ir/suspense_reads.hpp"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::compiler::codegen::internal {
namespace {

std::string effect_id_of(const ir::Component& component, const ir::Handler& handler) {
    for (const ir::Effect& effect : component.effects) {
        if (effect.handler == handler.id) {
            return effect.id;
        }
    }
    return handler.id;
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

bool is_async_event_handler(const ir::Component& component, const ir::Handler& handler) {
    return handler.async && !is_async_effect_handler(component, handler.id);
}

bool is_async_effect_handler(const ir::Component& component, const std::string& handler_id) {
    return std::any_of(
        component.effects.begin(), component.effects.end(),
        [&](const ir::Effect& effect) { return effect.async && effect.handler == handler_id; });
}

std::string async_run_signature(const ir::Component& component, const ir::Handler& handler,
                                std::span<const ir::RecordType> records) {
    return method_name(handler.id) +
           (is_async_event_handler(component, handler)
                ? "_run(tessera::runtime::TaskContext tessera_context, std::uint32_t "
                  "tessera_generation"
                : "(tessera::runtime::TaskContext tessera_context") +
           render_copy_params(render_reads(handler.actions, component), records) + ")";
}

bool has_async_handlers(const ir::Component& component) {
    return std::ranges::any_of(component.handlers, [&](const ir::Handler& handler) {
        return is_async_event_handler(component, handler);
    });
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

    // The run reads a resource key: emit the locals and closures its steps check.
    bool keys(std::span<const std::size_t> resources, std::span<const ir::Param> scope) {
        keyed_ = !resources.empty();
        return !keyed_ || emit_stale_prologue(writer_, component_, resources, scope, error_);
    }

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
            if (action.kind != ir::ActionKind::Try) {
                gate_step();
            }
        }
        return flush(actions.subspan(begin), scope);
    }

private:
    // After a step: a suspended app holds the run here until it is back (ADR-124 decision 4).
    void gate_step() {
        writer_.line(std::string("if (!co_await ") + kAsyncHost + "->deliver()) {");
        finish_and_return();
        writer_.line("}");
        if (keyed_) {
            // ADR-124 decision 1.7: a response for a key that changed is dropped here.
            writer_.line("if (tessera_stale()) {");
            writer_.line(std::string("    ") + kAsyncHost + "->note_stale_drop();");
            finish_and_return();
            writer_.line("}");
        }
    }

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
        // One batch, for the parent handlers its callback props call; the block must not close over
        // a task local a later await names. The handler's own reads are copies either way.
        const bool batch = needs_state_batch(actions) &&
                           std::ranges::none_of(actions, [](const ir::Action& action) {
                               return action.kind == ir::ActionKind::CreateTask;
                           });
        if (batch) {
            writer_.line("{");
            writer_.line("const tessera::ui::StateBatch tessera_batch;");
        }
        write_block(writer_, *body);
        if (batch) {
            writer_.line("}");
        }
        if (has_update_) {
            writer_.line("apply_state();");
        }
        writer_.line("schedule_update();");
        if (keyed_) {
            writer_.line("tessera_keep_keys();");
        }
        return true;
    }

    bool await_step(const ir::Action& action, std::vector<ir::Param>& scope) {
        if (action.method == "task") {
            return await_task(action, scope);
        }
        if (action.method == "call") {
            return await_call(action, scope);
        }
        if (action.method == "fetch") {
            return emit_fetch_step(writer_, action, ++fetches_, component_, records_, scope,
                                   error_);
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
        if (action.method == "fetch") {
            return emit_fetch_child(writer_, action, ++fetches_, context, component_, records_,
                                    scope, call, error_);
        }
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
        // A failure waits like a value does: its clauses write state too.
        writer_.line("if (" + error_var + ") {");
        ++writer_.indent;
        gate_step();
        --writer_.indent;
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
            writer_.line("    if (auto* const tessera_async_host = " + std::string(kAsyncHost) +
                         ") {");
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
    int fetches_ = 0;
    bool keyed_ = false;
};

bool awaits_a_service(std::span<const ir::Action> actions) {
    for (const ir::Action& action : actions) {
        if ((action.kind == ir::ActionKind::Await && action.method != "sleep") ||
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
    writer.open("tessera::runtime::Task<void> " + component.name +
                "::" + async_run_signature(component, handler, records));
    // An effect with no `await` never reads its context.
    writer.line("(void)tessera_context;");
    const std::string finish_line =
        event_handler ? std::string("if (auto* const tessera_async_host = ") + kAsyncHost +
                            ") { tessera_async_host->finish(" + handler_slot_name(handler) +
                            ", tessera_generation); }"
                      : std::string();
    if (event_handler) {
        writer.line("(void)tessera_generation;");
    }
    // The run outlives this render: it keeps the values the handler saw.
    const std::vector<ir::Param> reads = render_reads(handler.actions, component);
    for (const ir::Param& read : reads) {
        writer.line("(void)" + render_copy_name(read.name) + ";");
    }
    AsyncBody body(writer, component, records, has_update, error, finish_line);
    for (const ir::Effect& effect : component.effects) {
        if (effect.handler == handler.id) {
            body.set_effect(effect.id);
        }
    }
    if (!body.keys(ir::resources_read_by(component, handler.actions), reads)) {
        return false;
    }
    // A service that fails is a value for the host (counted and reported), never an exception into
    // the frame loop; cancellation passes through untouched.
    const bool guarded = awaits_a_service(handler.actions);
    if (guarded) {
        writer.line("try {");
        ++writer.indent;
    }
    if (!body.steps(handler.actions, reads)) {
        return false;
    }
    if (guarded) {
        --writer.indent;
        writer.line("} catch (const tessera::runtime::TaskCancelled&) {");
        writer.line("    throw;");
        writer.line("} catch (const std::exception& tessera_ex) {");
        writer.line("    if (auto* const tessera_async_host = " + std::string(kAsyncHost) + ") {");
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
