// SPDX-License-Identifier: MIT

// IR actions -> C++ handler statements (issue #327: split out of `emit_expr.cpp`, which had grown
// past the 500-line hard limit).
//
// An action is one side effect a handler performs (`setOpen(false)`, `anim::fade.set(1)`), and this
// is the whole of its C++ spelling: focus/blur, callback props, navigation, state and animation
// sets, and the guarded-statement wrapper. It lives beside the expression emitter rather than in it
// because it is a different job - actions emit *statements* into a handler body, expressions emit
// an rvalue - and the two only meet at `emit_expr`.

#include "context_handlers.hpp"
#include "emit_behaviors.hpp"
#include "emit_call_prop.hpp"
#include "emit_control.hpp"
#include "emit_environment.hpp"
#include "emit_expr_actions.hpp"
#include "emit_field_array_action.hpp"
#include "emit_mutations.hpp"
#include "emit_payload_locals.hpp"
#include "emit_state_set.hpp"
#include "emit_timers.hpp"
#include "events/emit_events.hpp"
#include "expr/emit_expr.hpp"

#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {
// One action as C++ statements appended to `body`; false with `error` set on failure. `records` is
// the module's record type table: a `set` of a record-typed state splits its dirty bit into one per
// changed field (ADR-056 decision 1, #834).
bool emit_one_action(const ir::Action& action, const ir::Component& component,
                     std::span<const ir::Param> params, std::span<const ir::RecordType> records,
                     std::string& body, std::string& error) {
    if (action.kind == ir::ActionKind::Focus || action.kind == ir::ActionKind::Blur) {
        // The component reaches the scene's FocusManager through `set_focus_manager`; before
        // the host provides one (or before build() assigns the ref) the call is a no-op.
        const std::string node = member_name(action.target);
        body += "if (focus_manager_ != nullptr && " + node + " != nullptr) {\n";
        if (action.kind == ir::ActionKind::Focus) {
            body += "focus_manager_->request_focus(" + node + ");\n";
        } else {
            body += "if (focus_manager_->focused() == " + node +
                    ") {\nfocus_manager_->clear_focus();\n}\n";
        }
        body += "}\n";
        return true;
    }
    if (action.kind == ir::ActionKind::OverlayFocusFirst) {
        // `focusFirst()` (the `focus="first"` Overlay policy): the component's one such binding
        // takes the call through its FocusManager; with none the handler is a silent no-op in the
        // generated code but a codegen error here, because a handler naming a popup the component
        // does not have is a mistake the author should see at generation time.
        const std::function<const ir::Node*(const ir::Node&)> find_first =
            [&](const ir::Node& node) -> const ir::Node* {
            if (node.kind == ir::NodeKind::Overlay) {
                const auto found = node.props.find("focus");
                if (found != node.props.end() && found->second &&
                    found->second->kind == ir::ExprKind::Literal) {
                    const auto* text = std::get_if<std::string>(&found->second->literal);
                    if (text != nullptr && *text == "first") {
                        return &node;
                    }
                }
            }
            for (const ir::Node& child : node.children) {
                if (const ir::Node* hit = find_first(child); hit != nullptr) {
                    return hit;
                }
            }
            return nullptr;
        };
        const ir::Node* overlay = find_first(component.root);
        if (overlay == nullptr) {
            error = "TESSERA_CODEGEN_UNSUPPORTED: `focusFirst()` needs a `focus=\"first\"` "
                    "Overlay in this component";
            return false;
        }
        // The binding member is named by the OverlaySite ordinal, which only the overlay plan
        // knows; the helper `overlay_focus_first_<node::N>` is declared next to the fields, so
        // the action just calls it (the ordinal lives in exactly one place).
        std::string helper = overlay->id;
        for (char& c : helper) {
            if (c == ':') {
                c = '_';
            }
        }
        body += "(void)overlay_focus_first_" + helper + "();\n";
        return true;
    }
    if (action.kind == ir::ActionKind::ScrollIntoView) {
        // The scroll system is a free function over the node (no host wiring): it moves every
        // scrolling ancestor until the node is visible, and does nothing while the ref is empty.
        const std::string node = member_name(action.target);
        body += "if (" + node + " != nullptr) {\n(void)tessera::ui::scroll_into_view(*" + node +
                ");\n}\n";
        return true;
    }
    if (action.kind == ir::ActionKind::ScrollTo || action.kind == ir::ActionKind::ScrollBy) {
        // Issue #1617: the programmatic form, so `scroll-behavior` (and reduced motion, which the
        // frame loop supplies) weighs in exactly as for a developer-C++ scroll. The two arguments
        // are ordinary pure expressions, emitted like a service call's.
        const std::string node = member_name(action.target);
        std::string arguments;
        for (std::size_t index = 0; index < action.args.size(); ++index) {
            const ExprEmission argument =
                emit_expr(*action.args[index], component, payload_field_locals(params));
            if (!argument.error.empty()) {
                error = argument.error;
                return false;
            }
            // The offsets are float in the engine call; an expression of type double would narrow
            // implicitly (C4244 under /WX on MSVC), so the generated code converts explicitly.
            const std::string text =
                index < 2 ? "static_cast<float>(" + argument.text + ")" : argument.text;
            arguments += (index == 0 ? "" : ", ") + text;
        }
        const char* callee = action.kind == ir::ActionKind::ScrollTo ? "scroll_to_programmatic"
                                                                     : "scroll_by_programmatic";
        body += "if (" + node + " != nullptr) {\n(void)tessera::ui::" + callee + "(*" + node +
                ", " + arguments + ");\n}\n";
        return true;
    }
    if (action.kind == ir::ActionKind::CallProp) {
        return emit_call_prop(action, component, params, body, error);
    }
    if (action.kind == ir::ActionKind::CallContext) {
        return emit_call_context(action, component, params, records, body, error);
    }
    // ADR-100: the handler records the request; the event adapter that called it ends the
    // dispatch once it returns (emit_events.cpp), because a typed payload parameter no longer
    // carries the scene event.
    if (action.kind == ir::ActionKind::StopPropagation) {
        body += "stop_propagation_requested_ = true;\n";
        return true;
    }
    if (action.kind == ir::ActionKind::PreventDefault) {
        body += "prevent_default_requested_ = true;\n";
        return true;
    }
    // Issue #1533: the loop jumps and the early return (emit_control.cpp).
    if (emit_jump_action(action, body)) {
        return true;
    }
    // ADR-066 item 4: a `dispatch({ type: "x" })` runs the handler the reducer's dispatch table
    // maps that literal to. Which handler it is decided at generation time, so there is no run-time
    // lookup and no payload: the generated call is the case's own method.
    if (action.kind == ir::ActionKind::Dispatch) {
        const ir::State* cell = nullptr;
        for (const ir::State& candidate : component.state) {
            if (candidate.id == action.target) {
                cell = &candidate;
            }
        }
        if (cell == nullptr) {
            error = "a dispatch names `" + action.target + "`, which is not a state variable";
            return false;
        }
        const ir::DispatchCase* entry = nullptr;
        for (const ir::DispatchCase& candidate : cell->dispatch) {
            if (candidate.action == action.action) {
                entry = &candidate;
            }
        }
        if (entry == nullptr) {
            error =
                "action `" + action.action + "` is not a case of `" + action.target + "`'s reducer";
            return false;
        }
        body += method_name(entry->handler) + "(tessera::ui::Event{});\n";
        return true;
    }
    // Issue #1524: `const task = svc.asyncMethod(args)` creates a lazy `Task<T>` local in the
    // coroutine, in the run's own cancellation unit. The later `await` names the same local.
    if (action.kind == ir::ActionKind::CreateTask) {
        const ir::Service* service = nullptr;
        for (const ir::Service& candidate : component.services) {
            if (candidate.id == action.target) {
                service = &candidate;
            }
        }
        if (service == nullptr) {
            error = "a task local names `" + action.target + "`, which is not a requirement";
            return false;
        }
        std::string call = service->name + "()." + action.callee + "(tessera_context";
        for (const ir::ExprPtr& arg : action.args) {
            const ExprEmission argument = emit_expr(*arg, component, payload_field_locals(params));
            if (!argument.error.empty()) {
                error = argument.error;
                return false;
            }
            call += ", " + argument.text;
        }
        body += "auto " + action.result + " = " + call + ");\n";
        return true;
    }
    // ADR-050 section 3.1 item 4 (issue #177): `nav.push(route)` calls the requirement's typed
    // accessor, the pointer attach_services() cached at mount (no lookup, no registry). Each
    // argument is an ordinary expression, so it reads props, state and the payload like a setter.
    if (action.kind == ir::ActionKind::CallService) {
        const ir::Service* service = nullptr;
        for (const ir::Service& candidate : component.services) {
            if (candidate.id == action.target) {
                service = &candidate;
            }
        }
        if (service == nullptr) {
            error = "a service call names `" + action.target + "`, which is not a requirement";
            return false;
        }
        std::string call = service->name + "()." + action.method + "(";
        for (std::size_t index = 0; index < action.args.size(); ++index) {
            const ExprEmission argument =
                emit_expr(*action.args[index], component, payload_field_locals(params));
            if (!argument.error.empty()) {
                error = argument.error;
                return false;
            }
            call += (index == 0 ? "" : ", ") + argument.text;
        }
        body += call + ");\n";
        return true;
    }
    if (action.kind == ir::ActionKind::Mutate) { // ADR-115
        return emit_mutate_action(action, component, params, body, error);
    }
    if (action.kind == ir::ActionKind::FieldArray) { // ADR-165
        return emit_field_array_action(action, component, params, body, error);
    }
    // ADR-104: a timer of an effect (emit_timers.cpp).
    if (action.kind == ir::ActionKind::StartTimer || action.kind == ir::ActionKind::ClearTimer) {
        return emit_timer_action(action, component, params, records, body, error);
    }
    if (!action.value) {
        error = "an action has no value expression";
        return false;
    }
    ExprEmission value;
    LocalBindings locals = payload_field_locals(params);
    bind_updater_param(action, component, locals);
    const ir::Expr& value_expr = *action.value;
    const std::size_t dot = value_expr.id.find('.');
    if (value_expr.kind == ir::ExprKind::Ref && dot != std::string::npos) {
        const std::string_view base = std::string_view(value_expr.id).substr(0, dot);
        const std::string_view field = std::string_view(value_expr.id).substr(dot + 1);
        for (const ir::Param& param : params) {
            if (field == "value" && param.name == base &&
                (param.type == "TextChangeEvent" || param.type == "TextSubmitEvent")) {
                value.text = "std::string(" + std::string(base) + ".value)";
                break;
            }
        }
    }
    if (value.text.empty() && action.value->kind == ir::ExprKind::Call &&
        action.value->id == "mapOf") {
        // ADR-111 item 4: `setM(new Map())` / `setM({ a: 1 })` assigns a braced map.
        value = emit_map_initializer(*action.value, component, locals, records);
    }
    if (value.text.empty() && action.value->kind == ir::ExprKind::Array) {
        // ADR-111 item 3: `setItems([])` / `setItems([a, b])` assigns a braced list.
        value = emit_initializer_expr(*action.value, component, records);
    }
    if (value.text.empty()) {
        value = emit_expr(*action.value, component, locals, records);
    }
    if (!value.error.empty()) {
        error = value.error;
        return false;
    }
    const std::string_view target = action.target;
    if (action.kind == ir::ActionKind::Set && target.rfind(kEnvPrefix, 0) == 0) {
        return emit_environment_set(action, component, value.text, body, error);
    }
    if (action.kind == ir::ActionKind::Set && target.rfind(kStatePrefix, 0) == 0) {
        return emit_state_set(action, component, records, value.text, body, error);
    }
    if (action.kind == ir::ActionKind::AnimSet && target.rfind(kAnimPrefix, 0) == 0) {
        // The controller moves the sampled field toward the value over the frame ticks; a snap
        // (`animate: false`, a zero duration) lands in the field at once. Timing is literal in
        // the IR, so the easing is parsed once per call site.
        const std::string controller = animated_controller_name(target);
        body += "{\n";
        if (animated_has_completion(component, target)) {
            // Which handler runs when THIS set completes; a set without one clears it, so a
            // superseded animation never fires the old callback.
            std::size_t handler_index = 0;
            for (std::size_t i = 0; i < component.handlers.size(); ++i) {
                if (!action.on_complete.empty() && component.handlers[i].id == action.on_complete) {
                    handler_index = i + 1;
                }
            }
            if (!action.on_complete.empty() && handler_index == 0) {
                error = "onComplete handler `" + action.on_complete + "` is not declared";
                return false;
            }
            body +=
                animated_on_complete_name(target) + " = " + std::to_string(handler_index) + ";\n";
        }
        if (!action.animate) {
            body += "tessera::ui::animation::ScalarOptions options;\noptions.animate = false;\n";
        } else if (action.spring.has_value()) {
            const ir::SpringTiming& spring = *action.spring;
            body += "tessera::ui::animation::ScalarOptions options;\n"
                    "options.spring = tessera::ui::animation::SpringConfig{};\n"
                    "options.spring->stiffness = static_cast<float>(" +
                    literal_text(spring.stiffness) +
                    ");\n"
                    "options.spring->damping = static_cast<float>(" +
                    literal_text(spring.damping) +
                    ");\n"
                    "options.spring->mass = static_cast<float>(" +
                    literal_text(spring.mass) + ");\n";
        } else if (action.duration_ms.has_value() || !action.easing.empty()) {
            body += "tessera::ui::animation::ScalarOptions options;\n";
            if (action.duration_ms.has_value()) {
                body +=
                    "options.duration_s = " + literal_text(*action.duration_ms / 1000.0) + ";\n";
            }
            if (!action.easing.empty()) {
                body += "static const tessera::ui::animation::Easing easing =\n"
                        "tessera::ui::animation::parse_easing(\"" +
                        action.easing + "\").easing;\noptions.easing = easing;\n";
            }
        } else {
            body += "const tessera::ui::animation::ScalarOptions options;\n";
        }
        body += controller + ".set(static_cast<double>(" + value.text + "), options);\n" +
                member_name(target) + " = " + controller + ".value();\n" + "dirty_.set(kBit_" +
                member_name(target) + ");\n" + "if (" + controller + ".active() || " + controller +
                ".completion_pending()) {\nschedule_update();\n}\n}\n";
        return true;
    }
    error = "unsupported action target `" + action.target + "`";
    return false;
}

} // namespace

std::optional<std::string> emit_actions(std::span<const ir::Action> actions,
                                        const ir::Component& component,
                                        std::span<const ir::Param> params,
                                        std::span<const ir::RecordType> records,
                                        std::string& error) {
    std::string body;
    for (const ir::Action& action : actions) {
        // ADR-066 item 2 and ADR-111 item 1: `if`/`else` and the `for...of` loop
        // (emit_control.cpp).
        if (action.kind == ir::ActionKind::If || action.kind == ir::ActionKind::ForEach ||
            action.kind == ir::ActionKind::ViewTransition) {
            if (!emit_control_action(action, component, params, records, body, error)) {
                return std::nullopt;
            }
            continue;
        }
        std::string one;
        if (!emit_one_action(action, component, params, records, one, error)) {
            return std::nullopt;
        }
        // Issue #1533: a guarded jump is the jump under its `if`, never a skipped fall-through.
        if ((action.kind == ir::ActionKind::Break || action.kind == ir::ActionKind::Continue) &&
            action.guard) {
            const ExprEmission jump_guard =
                emit_expr(*action.guard, component, payload_field_locals(params));
            if (!jump_guard.error.empty()) {
                error = jump_guard.error;
                return std::nullopt;
            }
            body += "if (" + condition_text(*action.guard, jump_guard.text) + ") {\n" + one + "}\n";
            continue;
        }
        if (!action.guard) {
            body += one;
            continue;
        }
        // A guarded statement (`e.key === "Escape" && setOpen(false)`, issue #236) runs only when
        // its pure guard holds.
        const ExprEmission guard =
            emit_expr(*action.guard, component, payload_field_locals(params));
        if (!guard.error.empty()) {
            error = guard.error;
            return std::nullopt;
        }
        body += "if (" + condition_text(*action.guard, guard.text) + ") {\n" + one + "}\n";
    }
    return body;
}

} // namespace tessera::compiler::codegen::internal
