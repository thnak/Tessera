// SPDX-License-Identifier: MIT

// `startViewTransition(update, options?)` in a handler body (ADR-151,
// docs/specs/view-transitions-v1.md section 3.1). The update arrow lowers with the same statement
// walk as any handler, so a transition accepts exactly the statements a handler does; the options
// are an object literal of literals, because the spec is a compile-time property of the call site.
// The host that runs the update is the implicit `svc::view_transition_host` requirement.

#include "handler_control_internal.hpp"
#include "tessera/compiler/lowering/source_span.hpp"
#include "tessera/compiler/rules/analyze.hpp"

#include <cmath>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::lowering::internal {
namespace {

constexpr std::string_view kShape =
    "a view transition is `startViewTransition(() => { setX(v); }, { effect, origin, duration, "
    "easing, reducedMotion })`: a parameterless arrow of handler statements and an optional "
    "object of literals (docs/specs/view-transitions-v1.md section 3.1)";

ir::Service view_transition_host_service(HookState& state, jsx::Span span) {
    ir::Service service;
    service.id = "svc::view_transition_host";
    service.name = "view_transition_host";
    service.type = "tessera::appfw::ViewTransitionHost";
    service.header = "tessera/appfw/view_transition_host.hpp";
    service.registry_id = "tessera.view_transitions";
    service.source = to_source_span(state.context.source_map, span, state.context.file);
    return service;
}

bool reject(HookState& state, const std::string& message, const jsx::Span& span) {
    fail_hook(state, "TESSERA_IR_UNSUPPORTED", message, span, kShape);
    return false;
}

bool string_option(HookState& state, const jsx::ObjectProperty& property,
                   std::initializer_list<std::string_view> allowed, std::string& out) {
    if (!property.value || property.value->kind != jsx::ExprKind::String) {
        return reject(state, "`" + property.key + "` is a string literal", property.key_span);
    }
    for (std::string_view candidate : allowed) {
        if (property.value->text == candidate) {
            out = property.value->text;
            return true;
        }
    }
    std::string list;
    for (std::string_view candidate : allowed) {
        list += (list.empty() ? "`" : ", `") + std::string(candidate) + "`";
    }
    return reject(state, "`" + property.key + "` is one of " + list, property.value->span);
}

// A number of milliseconds or one of the spec's duration tokens.
bool duration_option(HookState& state, const jsx::ObjectProperty& property, double& out) {
    const jsx::Expr* value = property.value.get();
    if (value != nullptr && value->kind == jsx::ExprKind::Number && std::isfinite(value->number) &&
        value->number >= 0.0) {
        out = value->number;
        return true;
    }
    if (value != nullptr && value->kind == jsx::ExprKind::String) {
        if (value->text == "fast") {
            out = 120.0;
            return true;
        }
        if (value->text == "normal") {
            out = 200.0;
            return true;
        }
        if (value->text == "slow") {
            out = 320.0;
            return true;
        }
    }
    return reject(state,
                  "`duration` is a number of milliseconds or `\"fast\"`, `\"normal\"`, `\"slow\"`",
                  property.key_span);
}

bool read_options(HookState& state, const jsx::Expr& options, ir::Action& action) {
    if (options.kind != jsx::ExprKind::Object || options.spread_base != nullptr ||
        !options.computed_keys.empty()) {
        return reject(state, "the options are an object literal", options.span);
    }
    for (const jsx::ObjectProperty& property : options.properties) {
        if (property.key == "effect") {
            if (!string_option(state, property, {"crossfade", "circle-reveal", "wipe", "slide"},
                               action.method)) {
                return false;
            }
        } else if (property.key == "origin") {
            if (!string_option(state, property, {"pointer", "center"}, action.target)) {
                return false;
            }
        } else if (property.key == "duration") {
            double ms = 0.0;
            if (!duration_option(state, property, ms)) {
                return false;
            }
            action.duration_ms = ms;
        } else if (property.key == "easing") {
            if (!property.value || property.value->kind != jsx::ExprKind::String ||
                property.value->text.empty()) {
                return reject(state, "`easing` is a CSS easing string", property.key_span);
            }
            action.easing = property.value->text;
        } else if (property.key == "reducedMotion") {
            if (!string_option(state, property, {"skip", "crossfade"}, action.callee)) {
                return false;
            }
        } else {
            return reject(state, "`" + property.key + "` is not an option of a view transition",
                          property.key_span);
        }
    }
    return true;
}

} // namespace

void add_view_transition_host(HookState& state, LoweredHooks& out) {
    if (!state.uses_view_transition) {
        return;
    }
    for (const ir::Service& service : out.services) {
        if (service.id == "svc::view_transition_host") {
            return;
        }
    }
    out.services.push_back(view_transition_host_service(state, state.view_transition_span));
}

bool is_view_transition_start_name(const HookState& state, std::string_view name) {
    return name == "startViewTransition" &&
           state.context.analysis.find(std::string(name)) == nullptr;
}

std::optional<ir::Action> lower_view_transition_call(HookState& state, const jsx::Expr& call,
                                                     const jsx::Expr& callee,
                                                     ComponentNames& names) {
    (void)names;
    if (callee.kind != jsx::ExprKind::Identifier ||
        !is_view_transition_start_name(state, callee.text)) {
        return std::nullopt; // not a view transition: the caller tries the other call forms
    }
    const jsx::Expr* update = call.operands.size() >= 2 ? call.operands[1].get() : nullptr;
    if (call.operands.size() > 3 || update == nullptr || update->kind != jsx::ExprKind::Arrow ||
        !update->params.empty() || update->is_async || update->operands.empty()) {
        reject(state,
               "`startViewTransition` takes a parameterless, non-async arrow with at least "
               "one statement and an optional options object",
               call.span);
        return std::nullopt;
    }
    ir::Action action;
    action.kind = ir::ActionKind::ViewTransition;
    if (call.operands.size() == 3 && call.operands[2] &&
        !read_options(state, *call.operands[2], action)) {
        return std::nullopt;
    }
    action.then_actions = lower_statements(state, *update, update->operands.size());
    if (state.error) {
        return std::nullopt;
    }
    if (action.then_actions.empty()) {
        reject(state, "the update of a view transition has no statement", update->span);
        return std::nullopt;
    }
    if (!state.uses_view_transition) {
        state.uses_view_transition = true;
        state.view_transition_span = call.span;
    }
    return action;
}

} // namespace tessera::compiler::lowering::internal
