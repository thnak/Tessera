// SPDX-License-Identifier: MIT

// Timers in an effect body (ADR-104, issue #1526): `setTimeout(cb, ms)` and `setInterval(cb, ms)`
// become a `startTimer` action, `clearTimeout(t)` / `clearInterval(t)` a `clearTimer`. The rules
// pass (rules/arrows.cpp) has already limited them to an inline effect body and its cleanup, so
// what is checked here is what only lowering knows: the call site's id, the callback's handler and
// that the callback is not itself a place a timer may start.

#include "handler_control_internal.hpp"
#include "tessera/compiler/lowering/source_span.hpp"
#include "tessera/compiler/rules/analyze.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::lowering::internal {
namespace {

// Mirrors `tessera::kMinTimerIntervalMs`; lowering may not link the runtime, so the
// generated-code test (codegen_timers_tsx_runtime) is what keeps the two in step.
constexpr double kMinTimerIntervalMs = 50.0;

constexpr std::string_view kTimerRule =
    "a timer starts in a `useEffect` body, with an arrow of setter calls or the name of an inline "
    "handler as the callback (docs/specs/jsx-subset-v1-jsx.md section 12.1)";

// ADR-104 follow-up 4 (issue #1526): the optional `{ keepAlive: true }` object on a timer call.
// Only one boolean literal property is accepted; the option is a compile-time property of the
// call site, not a runtime value, so no dynamic read exists.
enum class KeepAliveOption : std::uint8_t { Invalid, Off, On };

KeepAliveOption parse_keep_alive(const jsx::Expr* options) {
    if (options == nullptr) {
        return KeepAliveOption::Off;
    }
    if (options->kind != jsx::ExprKind::Object || options->spread_base != nullptr ||
        !options->computed_keys.empty() || options->properties.size() != 1) {
        return KeepAliveOption::Invalid;
    }
    const jsx::ObjectProperty& property = options->properties.front();
    if (property.key != "keepAlive" || !property.value ||
        property.value->kind != jsx::ExprKind::Boolean) {
        return KeepAliveOption::Invalid;
    }
    return property.value->boolean ? KeepAliveOption::On : KeepAliveOption::Off;
}

ir::Service timer_host_service(HookState& state, const jsx::Expr& call) {
    ir::Service service;
    service.id = "svc::timer_host";
    service.name = "timer_host";
    service.type = "tessera::appfw::TimerHost";
    service.header = "tessera/appfw/timer_host.hpp";
    service.registry_id = "tessera.timers";
    service.source = to_source_span(state.context.source_map, call.span, state.context.file);
    return service;
}

// ADR-104 follow-up 5: a literal delay under the clamp of `TimerHost` is raised to it at run time,
// so the source states a period the app will not honor. Only a literal is checked; an expression is
// clamped silently. `setTimeout` is not clamped.
void warn_if_below_clamp(HookState& state, const jsx::Expr& call, const std::string& name,
                         const ir::Expr& delay) {
    const bool periodic = name == "setInterval" || name == "useInterval" || name == "useNow";
    if (!periodic || delay.kind != ir::ExprKind::Literal) {
        return;
    }
    double ms = 0.0;
    if (const auto* integer = std::get_if<std::int64_t>(&delay.literal)) {
        ms = static_cast<double>(*integer);
    } else if (const auto* real = std::get_if<double>(&delay.literal)) {
        ms = *real;
    } else {
        return;
    }
    // `useNow(0)` (or less) reads the clock once and arms nothing, so it is never clamped.
    if (ms >= kMinTimerIntervalMs || (name == "useNow" && ms <= 0.0)) {
        return;
    }
    state.out->warnings.push_back(jsx::Diagnostic{
        "TESSERA_JSX_TIMER_INTERVAL_CLAMPED", jsx::Severity::Warning,
        "the interval of `" + name + "` is raised to " +
            std::to_string(static_cast<int>(kMinTimerIntervalMs)) + " ms at run time",
        state.context.source_map.resolve(call.span),
        "write a delay of at least " + std::to_string(static_cast<int>(kMinTimerIntervalMs)) +
            " ms, or drive the change with an animation (ADR-090)",
        std::nullopt, std::string(state.context.file)});
}

// The generated component reaches the host through this requirement, so startup validation names
// a component that needs a `TimerHost` the composition root did not provide.
void require_timer_host(HookState& state, const jsx::Expr& call) {
    for (const ir::Service& service : state.out->services) {
        if (service.id == "svc::timer_host") {
            return;
        }
    }
    state.out->services.push_back(timer_host_service(state, call));
}

} // namespace

// The `handler::N` of the parameterless inline handler `name` declared in this component, or
// nullopt for anything else (undeclared, native `bind::`, with parameters, not an arrow). The id
// is derived from the declaration order exactly as `lower_hooks` numbers inline handlers, so a
// handler declared after the setter call resolves without lowering it first, and a handler that
// completes into itself needs no recursion.
std::optional<std::string> inline_handler_id(const HookState& state, const std::string& name) {
    unsigned number = 0;
    for (const jsx::Statement& statement : state.context.component.body) {
        if (!statement.init || statement.init->kind != jsx::ExprKind::Arrow ||
            statement.names.empty() || !statement.bind_id.empty()) {
            continue;
        }
        const rules::ArrowInfo* info = state.context.analysis.find_arrow(statement.init.get());
        if (info == nullptr || info->role != rules::ArrowRole::InlineHandler) {
            continue;
        }
        ++number;
        const bool named = std::find(statement.names.begin(), statement.names.end(), name) !=
                           statement.names.end();
        if (named) {
            if (!statement.init->params.empty()) {
                return std::nullopt;
            }
            return "handler::" + std::to_string(number);
        }
    }
    return std::nullopt;
}

bool is_timer_start_name(const HookState& state, std::string_view name) {
    return (name == "setTimeout" || name == "setInterval" || name == "tesseraTimeout" ||
            name == "tesseraInterval") &&
           state.context.analysis.find(std::string(name)) == nullptr;
}

std::optional<ir::Action> lower_timer_start(HookState& state, const jsx::Expr& call,
                                            ComponentNames& names) {
    // `tesseraTimeout` / `tesseraInterval` are what `useTimeout` / `useInterval` rewrite to
    // (shim_timers.cpp); a message names the hook the author wrote.
    const std::string& callee = call.operands[0]->text;
    const bool latest = callee.starts_with("tessera");
    const bool one_shot = callee.ends_with("Timeout");
    const std::string name = !latest ? callee : one_shot ? "useTimeout" : "useInterval";
    if (state.out == nullptr || state.in_timer_callback) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "`" + name + "` is only available in a `useEffect` body", call.span, kTimerRule);
        return std::nullopt;
    }
    if ((call.operands.size() != 3 && call.operands.size() != 4) || !call.operands[1] ||
        !call.operands[2]) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "`" + name + "` takes a callback, a delay and an optional `{ keepAlive: true }`",
                  call.span, kTimerRule);
        return std::nullopt;
    }
    const KeepAliveOption keep_option =
        parse_keep_alive(call.operands.size() == 4 ? call.operands[3].get() : nullptr);
    if (keep_option == KeepAliveOption::Invalid) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "the options of `" + name + "` are `{ keepAlive: true }`",
                  call.operands[3] ? call.operands[3]->span : call.span, kTimerRule);
        return std::nullopt;
    }
    const jsx::Expr& callback = *call.operands[1];
    std::string handler;
    if (callback.kind == jsx::ExprKind::Arrow) {
        state.in_timer_callback = true;
        std::vector<ir::Action> actions =
            lower_statements(state, callback, callback.operands.size());
        state.in_timer_callback = false;
        if (state.error) {
            return std::nullopt;
        }
        if (const std::optional<jsx::Diagnostic> violation =
                check_callback_calls(state.context, {}, actions, callback.span)) {
            state.error = violation;
            return std::nullopt;
        }
        handler = state.out->add_handler(
            {}, std::move(actions),
            to_source_span(state.context.source_map, callback.span, state.context.file));
    } else if (callback.kind == jsx::ExprKind::Identifier) {
        const std::optional<std::string> id = inline_handler_id(state, callback.text);
        if (!id) {
            fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                      "timer callback `" + callback.text +
                          "` is not a parameterless inline handler declared in this component",
                      callback.span, kTimerRule);
            return std::nullopt;
        }
        handler = *id;
    } else {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED", "the callback of `" + name + "` is an arrow",
                  callback.span, kTimerRule);
        return std::nullopt;
    }
    ir::ExprPtr delay = lower_component_expression(state, *call.operands[2], names);
    if (!delay) {
        return std::nullopt;
    }
    warn_if_below_clamp(state, call, name, *delay);
    require_timer_host(state, call);
    ir::Action action;
    action.kind = ir::ActionKind::StartTimer;
    action.target = "timer::" + std::to_string(state.next_timer++);
    action.value = std::move(delay);
    action.method = one_shot ? "timeout" : "interval";
    action.callback = std::move(handler);
    action.latest_callback = latest;
    action.keep_alive = keep_option == KeepAliveOption::On;
    return action;
}

namespace {

// Issue #1611: `tesseraClock(setter, ms)`, the statement `useNow` rewrites to. A `startTimer`
// of method `now` whose `result` is the state cell the clock writes.
std::optional<ir::Action> lower_clock_tick(HookState& state, const jsx::Expr& call,
                                           ComponentNames& names) {
    constexpr std::string_view kClockRule =
        "`useNow(ms)` is a component-body statement `const now = useNow(ms);` "
        "(docs/specs/jsx-subset-v1-jsx.md section 12.1)";
    if (state.out == nullptr || state.in_timer_callback ||
        (call.operands.size() != 3 && call.operands.size() != 4) || !call.operands[1] ||
        !call.operands[2] || call.operands[1]->kind != jsx::ExprKind::Identifier) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED", "the clock of `useNow` is not in its form",
                  call.span, kClockRule);
        return std::nullopt;
    }
    const KeepAliveOption keep_option =
        parse_keep_alive(call.operands.size() == 4 ? call.operands[3].get() : nullptr);
    if (keep_option == KeepAliveOption::Invalid) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "the options of `useNow` are `{ keepAlive: true }`",
                  call.operands[3] ? call.operands[3]->span : call.span, kClockRule);
        return std::nullopt;
    }
    const NamedSetter* setter = state.out->find_setter(call.operands[1]->text);
    if (setter == nullptr) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "`" + call.operands[1]->text + "` is not the setter of a state cell", call.span,
                  kClockRule);
        return std::nullopt;
    }
    ir::ExprPtr period = lower_component_expression(state, *call.operands[2], names);
    if (!period) {
        return std::nullopt;
    }
    warn_if_below_clamp(state, call, "useNow", *period);
    require_timer_host(state, call);
    ir::Action action;
    action.kind = ir::ActionKind::StartTimer;
    action.target = "timer::" + std::to_string(state.next_timer++);
    action.value = std::move(period);
    action.method = "now";
    action.result = setter->state_id;
    action.keep_alive = keep_option == KeepAliveOption::On;
    return action;
}

} // namespace

bool lower_timer_const(HookState& state, const jsx::Expr& statement, ComponentNames& names,
                       std::vector<ir::Action>& actions) {
    const jsx::Expr& init = *statement.operands[0];
    if (init.kind != jsx::ExprKind::Call || init.operands.empty() || !init.operands[0] ||
        init.operands[0]->kind != jsx::ExprKind::Identifier ||
        !is_timer_start_name(state, init.operands[0]->text)) {
        return false;
    }
    std::optional<ir::Action> timer = lower_timer_start(state, init, names);
    if (timer) {
        state.timer_handles.emplace_back(statement.text, timer->target);
        actions.push_back(std::move(*timer));
    }
    return true;
}

std::optional<ir::Action> lower_timer_call(HookState& state, const jsx::Expr& call,
                                           const jsx::Expr& callee, ComponentNames& names) {
    if (is_timer_start_name(state, callee.text)) {
        return lower_timer_start(state, call, names);
    }
    if (callee.text == "tesseraClock" && state.context.analysis.find(callee.text) == nullptr) {
        return lower_clock_tick(state, call, names);
    }
    if ((callee.text != "clearTimeout" && callee.text != "clearInterval") ||
        state.context.analysis.find(callee.text) != nullptr) {
        return std::nullopt; // not a timer call: the caller tries the other forms
    }
    if (call.operands.size() != 2 || !call.operands[1] ||
        call.operands[1]->kind != jsx::ExprKind::Identifier) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "`" + callee.text + "` takes the handle of a timer this effect started",
                  call.span, kTimerRule);
        return std::nullopt;
    }
    for (auto it = state.timer_handles.rbegin(); it != state.timer_handles.rend(); ++it) {
        if (it->first == call.operands[1]->text) {
            ir::Action action;
            action.kind = ir::ActionKind::ClearTimer;
            action.target = it->second;
            return action;
        }
    }
    fail_hook(state, "TESSERA_IR_UNSUPPORTED",
              "`" + call.operands[1]->text + "` is not the handle of a timer this effect started",
              call.operands[1]->span, kTimerRule);
    return std::nullopt;
}

} // namespace tessera::compiler::lowering::internal
