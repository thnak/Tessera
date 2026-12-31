// SPDX-License-Identifier: MIT

// `useEffect` lowering (docs/specs/ir-v1.md sections 2 and 6): an annotated effect owns a protected
// region (a Binding); an effect made of setter and service calls runs an inline handler instead
// (#1228; a setter-only cleanup too, #1235), lowered after the body pass so its `handler::N`
// follows every declared handler.

#include "expression_lowering_internal.hpp"
#include "handler_control_internal.hpp"
#include "hook_lowering_internal.hpp"
#include "tessera/compiler/lowering/source_span.hpp"
#include "tessera/compiler/rules/analyze.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

std::string prefixed(std::string_view prefix, const std::string& name) {
    return std::string(prefix) + name;
}

std::optional<std::string> dependency_id(const rules::ComponentAnalysis& analysis,
                                         const std::string& name) {
    // `feed.status` of a `useResource` binding (pending-ui-v1.md section 3.1).
    if (const std::size_t dot = name.find('.'); dot != std::string::npos) {
        const rules::Symbol* base = analysis.find(name.substr(0, dot));
        if (base != nullptr && base->kind == rules::SymbolKind::Resource) {
            return prefixed("res::", name);
        }
        // `current.id` of a record observable: the dependency is that field's value (#1228).
        if (base != nullptr && base->kind == rules::SymbolKind::Observable) {
            return prefixed("obs::", name);
        }
        // `aim.leaving` of a behavior hook binding (behavior-hooks-v1.md section 5): the
        // dependency is the output's accessor reference. A named behavior hook binding is not a
        // component symbol (it has no value of its own), so the analysis's behavior list is the
        // authority.
        const std::string base_name = name.substr(0, dot);
        for (const rules::BehaviorInfo& behavior : analysis.behaviors) {
            if (behavior.name != base_name || behavior.value_name == behavior.name) {
                continue;
            }
            const std::string field = name.substr(dot + 1);
            for (const std::string& output : behavior.outputs) {
                if (output == field) {
                    return prefixed("beh::", name);
                }
            }
        }
        return std::nullopt;
    }
    const rules::Symbol* symbol = analysis.find(name);
    if (symbol == nullptr) {
        return std::nullopt;
    }
    switch (symbol->kind) {
    case rules::SymbolKind::Prop:
        return prefixed("prop::", name);
    case rules::SymbolKind::State:
        return prefixed("state::", name);
    case rules::SymbolKind::AnimatedValue:
        return prefixed("anim::", name);
    case rules::SymbolKind::Observable:
        return prefixed("obs::", name);
    case rules::SymbolKind::Environment:
        return prefixed("env::", name);
    default:
        return std::nullopt;
    }
}

constexpr std::string_view kAwaitRule =
    "an async effect awaits `sleep(ms)` (docs/specs/jsx-subset-v1-jsx.md section 12.1)";

// The implicit requirement of an async effect: the host its run is spawned through. It is declared
// like any `useService` requirement, so startup validation names a component whose host is missing.
void require_async_effect_host(HookState& state, LoweredHooks& out, const jsx::Expr& arrow) {
    for (const ir::Service& service : out.services) {
        if (service.id == "svc::async_effect_host") {
            return;
        }
    }
    ir::Service service;
    service.id = "svc::async_effect_host";
    service.name = "async_effect_host";
    service.type = "tessera::appfw::AsyncEffectHost";
    service.header = "tessera/appfw/async_effect_host.hpp";
    service.registry_id = "tessera.async_effects";
    service.source = to_source_span(state.context.source_map, arrow.span, state.context.file);
    out.services.push_back(std::move(service));
}

} // namespace

namespace {

// A local of an async effect is a C++ local of the generated coroutine under the same name, so a
// name that is a C++ keyword (or one the generated code uses) cannot be one.
bool usable_local_name(const std::string& name) {
    static const char* const kReserved[] = {"alignas",   "alignof",     "asm",
                                            "auto",      "bool",        "char",
                                            "class",     "co_await",    "co_return",
                                            "co_yield",  "concept",     "constexpr",
                                            "decltype",  "delete",      "double",
                                            "explicit",  "extern",      "float",
                                            "friend",    "goto",        "inline",
                                            "int",       "long",        "mutable",
                                            "namespace", "noexcept",    "nullptr",
                                            "operator",  "private",     "protected",
                                            "public",    "register",    "requires",
                                            "short",     "signed",      "sizeof",
                                            "static",    "struct",      "template",
                                            "this",      "typedef",     "typeid",
                                            "typename",  "union",       "unsigned",
                                            "using",     "virtual",     "void",
                                            "volatile",  "apply_state", "schedule_update",
                                            "update",    "mount",       "unmount",
                                            "build"};
    if (name.rfind("tessera_", 0) == 0) {
        return false;
    }
    for (const char* word : kReserved) {
        if (name == word) {
            return false;
        }
    }
    return true;
}

} // namespace

bool usable_async_local(const std::string& name) {
    return usable_local_name(name);
}

std::optional<ir::Action> lower_await_statement(HookState& state, const jsx::Expr& statement,
                                                ComponentNames& names) {
    if (!state.in_async_effect) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "`await` is only available in a `useAsyncEffect` body", statement.span,
                  kAwaitRule);
        return std::nullopt;
    }
    const jsx::Expr* call = statement.operands.size() == 1 ? statement.operands[0].get() : nullptr;
    if (call != nullptr && is_join_call(*call)) {
        return lower_join_call(state, *call, names); // ADR-124 slice 6
    }
    if (call != nullptr && call->kind == jsx::ExprKind::Call && !call->operands.empty() &&
        call->operands[0] && call->operands[0]->kind == jsx::ExprKind::Member &&
        call->operands[0]->operands.size() == 1 && call->operands[0]->operands[0] &&
        (call->operands[0]->operands[0]->kind == jsx::ExprKind::Identifier ||
         is_fetch_start(state, *call->operands[0]->operands[0]))) {
        return lower_await_service_call(state, *call, names);
    }
    if (call != nullptr && call->kind == jsx::ExprKind::Identifier) {
        return lower_await_task(state, statement);
    }
    if (call == nullptr || call->kind != jsx::ExprKind::Call || call->operands.size() != 2 ||
        !call->operands[0] || call->operands[0]->kind != jsx::ExprKind::Identifier ||
        call->operands[0]->text != "sleep" || !call->operands[1] ||
        state.context.analysis.find("sleep") != nullptr) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "only `await sleep(ms)`, `await service.method(...)` and `await task` can be "
                  "awaited",
                  statement.span, kAwaitRule);
        return std::nullopt;
    }
    ir::ExprPtr delay = lower_component_expression(state, *call->operands[1], names);
    if (!delay) {
        return std::nullopt;
    }
    ir::Action action;
    action.kind = ir::ActionKind::Await;
    action.method = "sleep";
    action.value = std::move(delay);
    return action;
}

// `await svc.method(args)` (issue #1524): the manifest method must be declared `async`, which the
// analysis checked; the manifest's return type types a bound result.
std::optional<ir::Action> lower_await_service_call(HookState& state, const jsx::Expr& call,
                                                   ComponentNames& names) {
    const jsx::Expr& callee = *call.operands[0];
    // `await fetch(url).then(r => r.json<T>())`: one fetch step (ADR-124, handler_fetch.cpp).
    if (callee.text == "then" && call.operands.size() == 2 && callee.operands.size() == 1 &&
        callee.operands[0] && is_fetch_start(state, *callee.operands[0])) {
        return lower_fetch_step(state, *callee.operands[0], *call.operands[1], names);
    }
    const rules::Symbol* receiver = state.context.analysis.find(callee.operands[0]->text);
    if (receiver == nullptr || receiver->kind != rules::SymbolKind::Service) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "only `await sleep(ms)` and `await service.method(...)` can be awaited",
                  call.span, kAwaitRule);
        return std::nullopt;
    }
    ir::Action action;
    action.kind = ir::ActionKind::Await;
    action.method = "call";
    action.target = "svc::" + receiver->name;
    action.callee = callee.text;
    for (const rules::ServiceUseInfo& use : state.context.analysis.service_uses) {
        if (use.name == receiver->name && use.decl != nullptr) {
            if (const auto* method = use.decl->find_method(callee.text)) {
                action.result_type = method->returns;
                action.idempotent = method->idempotent;
            }
        }
    }
    for (std::size_t index = 1; index < call.operands.size(); ++index) {
        ir::ExprPtr argument = call.operands[index]
                                   ? lower_component_expression(state, *call.operands[index], names)
                                   : nullptr;
        if (!argument) {
            return std::nullopt;
        }
        action.args.push_back(std::move(argument));
    }
    return action;
}

bool lower_await_const(HookState& state, const jsx::Expr& statement, ComponentNames& names,
                       std::vector<ir::Action>& actions) {
    const jsx::Expr& init = *statement.operands[0];
    if (lower_join_const(state, statement, names, actions)) {
        return true;
    }
    if (init.kind != jsx::ExprKind::Unary || init.text != "await") {
        return false;
    }
    if (!usable_local_name(statement.text)) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "`" + statement.text +
                      "` cannot name an awaited result: it is a C++ keyword or a "
                      "name the generated code uses",
                  statement.span, "rename the local");
        return true;
    }
    std::optional<ir::Action> step = lower_await_statement(state, init, names);
    if (!step) {
        return true;
    }
    if ((step->method != "call" && step->method != "task" && step->method != "fetch") ||
        step->result_type.empty() || step->result_type == "void") {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "only an awaited service method or task that returns a value can be bound with "
                  "`const`",
                  statement.span, kAwaitRule);
        return true;
    }
    step->result = statement.text;
    names.add_local(statement.text);
    actions.push_back(std::move(*step));
    return true;
}

std::optional<ir::Action> lower_try_action(HookState& state, const jsx::Expr& statement,
                                           const jsx::Expr& arrow, ComponentNames& names) {
    if (!state.in_async_effect || statement.operands.size() != 3) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "`try` is only available in a `useAsyncEffect` body", statement.span, kAwaitRule);
        return std::nullopt;
    }
    ir::Action action;
    action.kind = ir::ActionKind::Try;
    action.has_catch = statement.boolean;
    const std::size_t mark = names.local_count();
    // Issue #1533: a jump lowering inside a try body would cross the boundary (and strand a
    // step), so the try is the one context where jumps are refused by name. The try lowered here
    // is always an async one, so the async rejection in `lower_jump_action` fires first; the
    // loop-depth reset keeps the message about the boundary either way.
    const std::size_t outer_loops = state.loop_depth;
    state.loop_depth = 0;
    action.then_actions = lower_branch(state, *statement.operands[0], arrow, names);
    state.loop_depth = outer_loops;
    names.truncate_locals(mark);
    if (state.error) {
        return std::nullopt;
    }
    if (statement.boolean) {
        if (!statement.text.empty()) {
            if (!usable_local_name(statement.text)) {
                fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                          "`" + statement.text + "` cannot name the caught error", statement.span,
                          "rename the local");
                return std::nullopt;
            }
            action.result = statement.text;
            names.add_local(statement.text);
        }
        action.catch_actions = lower_branch(state, *statement.operands[1], arrow, names);
        names.truncate_locals(mark);
        if (state.error) {
            return std::nullopt;
        }
    }
    action.finally_actions = lower_branch(state, *statement.operands[2], arrow, names);
    names.truncate_locals(mark);
    if (state.error) {
        return std::nullopt;
    }
    return action;
}

void lower_pending_effects(HookState& state, LoweredHooks& out) {
    state.out = &out;
    for (const PendingEffect& pending : state.pending_effects) {
        const jsx::Expr& arrow = *pending.arrow;
        state.in_async_effect = arrow.is_async;
        // Issue #1533: an async effect forbids jumps outright; a sync effect may hold them only
        // inside its own loops, which `lower_statements` resets per arrow.
        state.in_async_handler = arrow.is_async;
        if (arrow.is_async) {
            if (pending.cleanup != nullptr) {
                fail_hook(state, "TESSERA_IR_UNSUPPORTED", "an async effect has no cleanup",
                          pending.cleanup->span, kAwaitRule);
                return;
            }
            out.effects[pending.effect].async = true;
            require_async_effect_host(state, out, arrow);
        }
        // With a cleanup the arrow's last statement is that `return`, which is no action.
        const std::size_t count = arrow.operands.size() - (pending.cleanup != nullptr ? 1 : 0);
        std::vector<ir::Action> actions = lower_statements(state, arrow, count);
        state.in_async_effect = false;
        state.in_async_handler = false;
        if (state.error) {
            return;
        }
        if (const std::optional<jsx::Diagnostic> violation =
                check_callback_calls(state.context, {}, actions, arrow.span)) {
            state.error = violation;
            return;
        }
        // Issue #1524: an `onError` callback is the catch body of the whole effect run. Wrapping
        // the actions in one `Try` reuses the existing catch lowering and codegen; an error
        // nothing catches still reaches `AsyncEffectHost::report_failure` (cancellation is not an
        // error and runs no clause).
        if (pending.on_error != nullptr) {
            const std::string catch_var =
                pending.on_error->params.empty() ? std::string() : pending.on_error->params.front();
            if (!catch_var.empty() && !usable_local_name(catch_var)) {
                fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                          "`" + catch_var +
                              "` cannot name the caught error of `onError`: it is a C++ keyword "
                              "or a name the generated code uses",
                          pending.on_error->span, "rename the parameter");
                return;
            }
            std::vector<ir::Action> caught =
                lower_statements(state, *pending.on_error, pending.on_error->operands.size());
            if (state.error) {
                return;
            }
            if (const std::optional<jsx::Diagnostic> violation =
                    check_callback_calls(state.context, {}, caught, pending.on_error->span)) {
                state.error = violation;
                return;
            }
            ir::Action wrapper;
            wrapper.kind = ir::ActionKind::Try;
            wrapper.has_catch = true;
            wrapper.result = catch_var;
            wrapper.then_actions = std::move(actions);
            wrapper.catch_actions = std::move(caught);
            actions.clear();
            actions.push_back(std::move(wrapper));
        }
        out.effects[pending.effect].handler = out.add_handler(
            {}, std::move(actions),
            to_source_span(state.context.source_map, arrow.span, state.context.file));
        // The effect is the async unit here, not its handler (ADR-124 marks event handlers only).
        out.handlers.back().async = false;
        if (pending.cleanup == nullptr) {
            continue;
        }
        std::vector<ir::Action> cleanup_actions = lower_actions(state, *pending.cleanup);
        if (state.error) {
            return;
        }
        if (const std::optional<jsx::Diagnostic> violation =
                check_callback_calls(state.context, {}, cleanup_actions, pending.cleanup->span)) {
            state.error = violation;
            return;
        }
        out.effects[pending.effect].cleanup = out.add_handler(
            {}, std::move(cleanup_actions),
            to_source_span(state.context.source_map, pending.cleanup->span, state.context.file));
    }
    state.pending_effects.clear();
    state.out = nullptr;
}

void lower_effect_hook(HookState& state, std::size_t index, LoweredHooks& out) {
    const HookLoweringContext& context = state.context;
    const jsx::Statement& statement = context.component.body[index];
    const rules::EffectInfo* info = nullptr;
    for (const rules::EffectInfo& candidate : context.analysis.effects) {
        if (candidate.statement == index) {
            info = &candidate;
            break;
        }
    }
    if (info == nullptr || info->body == nullptr) {
        fail_hook(state, "TESSERA_IR_MALFORMED", "the analysis did not classify this `useEffect`",
                  statement.span);
        return;
    }
    // Every effect body is developer code in a protected region (docs/specs/ir-v1.md section 2
    // requires `handler` to be a binding id), and the only stable region id comes from the
    // annotation. A generated position-based id would break across edits (decision 5).
    // An effect made of setter and service calls only needs no native region (#1228, and
    // its cleanup is one too, #1235): its body becomes an inline handler, like an event handler of
    // the same shape. Its id is the effect's ordinal, since there is no annotation to name it.
    const bool inline_body = statement.bind_id.empty() && info->inline_body;
    if (info->body->is_async && !inline_body) {
        fail_hook(
            state, "TESSERA_IR_UNSUPPORTED",
            "an async effect is an inline body: a native `bind::` region cannot hold an `await`",
            statement.span, kAwaitRule);
        return;
    }
    if (statement.bind_id.empty() && !inline_body) {
        fail_hook(state, "TESSERA_IR_BINDING",
                  "a `useEffect` needs a `// Note: bind::<id>` annotation: its body is a protected "
                  "region in generated C++, unless it is made of setter and service calls only",
                  statement.span, "add `// Note: bind::<id>` on the line before it");
        return;
    }
    ir::Effect effect;
    effect.id = inline_body ? "effect::inline" + std::to_string(out.effects.size() + 1)
                            : prefixed("effect::", statement.bind_id);
    if (!inline_body) {
        effect.handler = prefixed("bind::", statement.bind_id);
    }
    effect.source = to_source_span(context.source_map, statement.span, context.file);
    for (const std::string& dependency : info->dependencies) {
        const std::optional<std::string> id = dependency_id(context.analysis, dependency);
        if (!id) {
            fail_hook(state, "TESSERA_IR_UNRESOLVED",
                      "effect dependency `" + dependency +
                          "` is not a prop, state variable or animated value",
                      statement.span);
            return;
        }
        effect.deps.push_back(*id);
    }
    if (inline_body) {
        state.pending_effects.push_back(
            PendingEffect{out.effects.size(), info->body, info->cleanup, info->on_error});
        out.effects.push_back(std::move(effect));
        return;
    }
    ir::Binding binding;
    binding.id = effect.handler;
    binding.component = out.component_id;
    binding.kind = ir::BindingKind::Effect;
    binding.source = to_source_span(context.source_map, statement.bind_span, context.file);
    binding.region = statement.bind_id;
    if (info->cleanup != nullptr) {
        effect.cleanup = prefixed("bind::", statement.bind_id + "_cleanup");
        ir::Binding cleanup;
        cleanup.id = effect.cleanup;
        cleanup.component = out.component_id;
        cleanup.kind = ir::BindingKind::Effect;
        cleanup.source = to_source_span(context.source_map, info->cleanup->span, context.file);
        cleanup.region = statement.bind_id + "_cleanup";
        out.bindings.push_back(std::move(cleanup));
    }
    out.bindings.push_back(std::move(binding));
    out.effects.push_back(std::move(effect));
}

} // namespace tessera::compiler::lowering::internal
