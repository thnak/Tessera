// SPDX-License-Identifier: MIT
//
// The preview session's scene-event bindings (issue #168, P4): which IR handler a scene node's
// event must run, and the callback that marks it reached. Split out of `scene_session.cpp`, which
// is at its size budget.
//
// The preview is an IR evaluator: it does not run the developer's C++. A click goes through the
// engine's own `ui::InputRouter`, and what that path reaches is a `Node::bind_event` callback this
// file installs; the callback runs the IR *preview body* of the node's handler through
// `eval::Evaluator::run`.

#include "scene_build.hpp"
#include "scene_session.hpp"
#include "scene_session_slots.hpp"
#include "tessera/compiler/eval/payload_use.hpp"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::cli {
namespace {

namespace ui = tessera::ui;

// A native binding with no preview body installs no actions. A static empty vector keeps the slot's
// "resolved, but nothing to run" state distinct from "not resolved at all", which is what decides
// whether a dispatch reports the handler as run or as unrun.
const std::vector<ir::Action> kNoActions{};

// The scene event type an IR event name maps to, for the events this slice binds. A click bubbles
// through bindings (event.cpp), so binding Click is what a scripted click needs.
constexpr ui::EventType* click_type() {
    static ui::EventType type = ui::EventType::Click;
    return &type;
}

// The scene event an `onAnimation*` / `onTransition*` IR event is delivered as (the frame
// pipeline's bubbling delivery, #1318), or null for any other event name.
const ui::EventType* animation_type(std::string_view event) {
    static const std::pair<std::string_view, ui::EventType> kTypes[] = {
        {"onAnimationStart", ui::EventType::AnimationStart},
        {"onAnimationIteration", ui::EventType::AnimationIteration},
        {"onAnimationEnd", ui::EventType::AnimationEnd},
        {"onAnimationCancel", ui::EventType::AnimationCancel},
        {"onTransitionRun", ui::EventType::TransitionRun},
        {"onTransitionStart", ui::EventType::TransitionStart},
        {"onTransitionEnd", ui::EventType::TransitionEnd},
        {"onTransitionCancel", ui::EventType::TransitionCancel},
    };
    for (const auto& [name, type] : kTypes) {
        if (name == event) {
            return &type;
        }
    }
    return nullptr;
}

bool is_animation_payload(const std::string& type) {
    return type == "AnimationEvent" || type == "TransitionEvent";
}

} // namespace

// The IR body of `handler_id` in `component`: a component handler (`handler::N`), or a native
// binding (`bind::X`) whose `preview` block is the body. False when neither exists. Shared with
// `scene_session_text.cpp` (declared in `scene_session_slots.hpp`).
bool resolve_body(const ir::IrModule& module, const ir::Component& component,
                  const std::string& handler_id, const std::vector<ir::Param>*& params,
                  const std::vector<ir::Action>*& actions) {
    for (const ir::Handler& handler : component.handlers) {
        if (handler.id == handler_id) {
            params = &handler.params;
            actions = &handler.actions;
            return true;
        }
    }
    for (const ir::Binding& binding : module.bindings) {
        if (binding.id != handler_id ||
            (binding.component != component.name && binding.component != component.id)) {
            continue;
        }
        params = &binding.params;
        actions = binding.preview ? &binding.preview->actions : &kNoActions;
        return true;
    }
    return false;
}

bool PreviewSession::call_handler(const std::string& handler_id,
                                  const std::vector<eval::Value>& arguments) {
    // One budget per direct call, reset here as `dispatch()` resets it per event.
    evaluator_.reset_steps();
    const std::vector<ir::Param>* params = nullptr;
    const std::vector<ir::Action>* actions = nullptr;
    if (!resolve_body(module_, component_, handler_id, params, actions) || actions == nullptr) {
        unrun_reason_ = "no handler or native binding with that id";
        return false;
    }
    if (params != nullptr && !params->empty() && params->size() > arguments.size()) {
        // A payload parameter the evaluator cannot bind (the scene path's rule): reported, not
        // run. A scalar parameter the caller supplied is bound below.
        unrun_reason_ = "the handler takes a payload parameter (`" + params->front().name +
                        "`), which the evaluator has no record value for";
        return false;
    }
    // Frame 0's scope with the caller's arguments bound, copied back on success exactly as
    // `run_captured_actions` copies a row handler's cells back.
    eval::Scope with_args = scope_;
    if (params != nullptr) {
        for (std::size_t index = 0; index < params->size() && index < arguments.size(); ++index) {
            with_args[(*params)[index].name] = arguments[index];
        }
    }
    if (!run_actions(0, *actions, &with_args)) {
        unrun_reason_ = "the handler body did not run (an evaluator error or the budget)";
        return false;
    }
    for (auto& [key, value] : scope_) {
        const auto found = with_args.find(key);
        if (found != with_args.end()) {
            value = std::move(found->second);
        }
    }
    // The scope changed: rebuild, as a dispatch that ran a handler does.
    rebuild();
    return true;
}

bool PreviewSession::run_actions_slice(std::size_t frame, std::span<const ir::Action> actions) {
    PreviewCallContext context{this, frame, active_call_};
    active_call_ = &context;
    evaluator_.set_prop_call_sink(&PreviewSession::on_prop_call, &context);
    evaluator_.set_prop_payload_sink(&PreviewSession::on_prop_payload, &context);
    const bool ok = evaluator_.run(actions, *frames_[frame].scope).has_value();
    active_call_ = context.outer;
    evaluator_.set_prop_call_sink(
        context.outer != nullptr ? &PreviewSession::on_prop_call : nullptr, context.outer);
    evaluator_.set_prop_payload_sink(
        context.outer != nullptr ? &PreviewSession::on_prop_payload : nullptr, context.outer);
    return ok;
}

bool PreviewSession::run_actions(std::size_t frame, const std::vector<ir::Action>& actions,
                                 eval::Scope* scope) {
    running_frame_ = frame;
    // An `async` handler is a task (ADR-124): the evaluator alone would skip its awaits.
    if (tasks_.start_handler(*frames_[frame].component, *frames_[frame].scope, actions, scope)) {
        return true;
    }
    if (scope != nullptr) {
        PreviewCallContext context{this, frame, active_call_};
        active_call_ = &context;
        evaluator_.set_prop_call_sink(&PreviewSession::on_prop_call, &context);
        evaluator_.set_prop_payload_sink(&PreviewSession::on_prop_payload, &context);
        const bool ok = evaluator_.run(actions, *scope).has_value();
        active_call_ = context.outer;
        evaluator_.set_prop_call_sink(
            context.outer != nullptr ? &PreviewSession::on_prop_call : nullptr, context.outer);
        evaluator_.set_prop_payload_sink(
            context.outer != nullptr ? &PreviewSession::on_prop_payload : nullptr, context.outer);
        return ok;
    }
    return run_actions_slice(frame, actions);
}

void PreviewSession::on_prop_payload(void* context, const std::string&,
                                     std::span<const eval::Value> payload) {
    auto* const call = static_cast<PreviewCallContext*>(context);
    call->session->payload_.assign(payload.begin(), payload.end());
}

// A `callProp` in a callee's handler: the caller's handler bound to that prop runs against the
// caller's scope. Scalar arguments (`(id: int) => ...`, ADR-162) bind to its parameters in order; a
// record payload needs a value the evaluator cannot build, so that is reported rather than run.
void PreviewSession::on_prop_call(void* context, const std::string& target, bool has_payload) {
    auto* const call = static_cast<PreviewCallContext*>(context);
    PreviewSession& self = *call->session;
    const SceneInstanceFrame& frame = self.frames_[call->frame];
    constexpr std::string_view kPrefix = "prop::";
    const std::string prop = target.rfind(kPrefix, 0) == 0 ? target.substr(kPrefix.size()) : target;
    const auto bound = frame.callbacks.find(prop);
    if (bound == frame.callbacks.end()) {
        return; // an unset callback is a no-op
    }
    const std::string& handler_id = bound->second;
    const std::vector<ir::Param>* params = nullptr;
    const std::vector<ir::Action>* actions = nullptr;
    const SceneInstanceFrame& caller = self.frames_[frame.parent];
    if (!resolve_body(self.module_, *caller.component, handler_id, params, actions)) {
        self.unrun_.push_back(handler_id);
        return;
    }
    const std::vector<eval::Value> payload = std::exchange(self.payload_, {});
    const std::size_t wanted = params != nullptr ? params->size() : 0;
    if ((has_payload && (payload.empty() || wanted > payload.size())) ||
        (!has_payload && wanted != 0)) {
        self.unrun_.push_back(handler_id);
        return;
    }
    // Issue #1196: the handler reads loop names of the list template the instance was built in;
    // they are bound in the caller's scope for the run and put back afterwards.
    eval::Scope& caller_scope = *caller.scope;
    std::vector<std::pair<std::string, std::optional<eval::Value>>> shadowed;
    const auto captured = frame.callback_captures.find(prop);
    if (captured != frame.callback_captures.end()) {
        for (const auto& [name, value] : captured->second) {
            const auto previous = caller_scope.find(name);
            shadowed.emplace_back(name, previous != caller_scope.end()
                                            ? std::optional<eval::Value>(previous->second)
                                            : std::nullopt);
            caller_scope[name] = value;
        }
    }
    for (std::size_t i = 0; i < wanted; ++i) {
        const std::string& name = (*params)[i].name;
        const auto previous = caller_scope.find(name);
        shadowed.emplace_back(name, previous != caller_scope.end()
                                        ? std::optional<eval::Value>(previous->second)
                                        : std::nullopt);
        caller_scope[name] = payload[i];
    }
    // Copy-on-success over the whole caller scope (the loop names above are restored
    // either way): a refused body leaves the caller exactly as it was.
    eval::Scope before_call = caller_scope;
    const bool ran = self.run_actions(frame.parent, *actions);
    if (!ran) {
        caller_scope = std::move(before_call);
    }
    for (auto it = shadowed.rbegin(); it != shadowed.rend(); ++it) {
        auto& [name, previous] = *it;
        if (previous) {
            caller_scope[name] = std::move(*previous);
        } else {
            caller_scope.erase(name);
        }
    }
    if (ran) {
        self.ran_.push_back(handler_id);
        self.dirty_ = true;
    } else {
        self.unrun_.push_back(handler_id);
    }
}

void PreviewSession::bind_handler(
    std::uint64_t automation_id, const std::string& event, const std::string& handler_id,
    std::size_t frame, const std::vector<std::pair<std::string, eval::Value>>& captures) {
    auto slot = std::make_unique<PreviewHandlerSlot>();
    slot->handler_id = handler_id;
    slot->frame = frame;
    // Issue #1199: the loop names the handler reads, with the item/index the node was built for.
    slot->captures = captures;
    const ir::Component& owner = *frames_[frame].component;

    (void)resolve_body(module_, owner, handler_id, slot->params, slot->actions);
    if (slot->actions == nullptr) {
        slot->reason = "no handler or native binding with that id in `" + owner.name + "`";
    } else if (is_native(handler_id, frame)) {
        slot->can_run = true;
    } else if (slot->params != nullptr && !slot->params->empty() &&
               !eval::runs_without_payload(*slot->actions, slot->params->front().name) &&
               !(animation_type(event) != nullptr &&
                 is_animation_payload(slot->params->front().type))) {
        // A payload-taking handler needs a record value (`ClickEvent`, `KeyEvent`) bound to its
        // parameter, which the evaluator cannot construct: the preview dispatches the event but
        // cannot run this body. Reported, never silently treated as "nothing happened".
        slot->reason = "the handler takes a payload parameter (`" + slot->params->front().name +
                       "`), which the evaluator has no record value for";
    } else {
        slot->can_run = true;
    }

    PreviewHandlerSlot* const raw = slot.get();
    slots_.push_back(std::move(slot));

    const ui::EventType* const animation = animation_type(event);
    if (event != "onClick" && animation == nullptr) {
        return; // an IR event with no scene counterpart in this slice
    }
    if (ui::Node* node = node_by_automation_id(automation_id)) {
        (void)node->bind_event(animation != nullptr ? *animation : *click_type(),
                               &PreviewSession::on_scene_event, raw);
    }
}

void PreviewSession::on_scene_event(void* context, const ui::Event& event) {
    auto* const slot = static_cast<PreviewHandlerSlot*>(context);
    if (slot != nullptr && ui::is_animation_event(event.type)) {
        // Delivered by the motion driver's frame pipeline, not by a dispatch: queue it for
        // `run_animation_handlers()`, which runs the body once the pipeline's tick has finished.
        slot->animation_events.emplace_back(std::string(event.text_bytes()), event.timestamp_s);
        return;
    }
    if (slot == nullptr || event.type != ui::EventType::Click) {
        return;
    }
    // The binding only reaches a handler that exists; the session runs it from the post-dispatch
    // pass, because a body that mutates state must not rebuild the tree it is being dispatched
    // through. Marking the slot is enough: the router visits ancestors in order, and `dispatch()`
    // runs every marked slot in binding order afterwards.
    slot->reached = true;
}

bool PreviewSession::run_animation_handlers() {
    bool any = false;
    for (const auto& slot : slots_) {
        if (slot->animation_events.empty()) {
            continue;
        }
        // Taken before running: a body that rebuilds must not see its own queue change under it.
        const auto events = std::move(slot->animation_events);
        slot->animation_events.clear();
        for (const auto& [name, elapsed] : events) {
            if (!slot->can_run || slot->actions == nullptr) {
                unrun_.push_back(slot->handler_id);
                continue;
            }
            eval::Scope& frame_scope = *frames_[slot->frame].scope;
            eval::Scope with_params = frame_scope;
            if (slot->params != nullptr && !slot->params->empty()) {
                const std::string& type = slot->params->front().type;
                eval::Record record;
                record.type = type;
                record.fields.push_back(
                    {type == "AnimationEvent" ? "animationName" : "propertyName",
                     eval::Value::of_string(name)});
                record.fields.push_back({"elapsedTime", eval::Value::of_float(elapsed)});
                with_params[slot->params->front().name] = eval::Value::of_record(std::move(record));
            }
            if (!run_actions(slot->frame, *slot->actions, &with_params)) {
                unrun_.push_back(slot->handler_id);
                continue;
            }
            ran_.push_back(slot->handler_id);
            for (auto& [key, value] : frame_scope) {
                const auto found = with_params.find(key);
                if (found != with_params.end()) {
                    value = std::move(found->second);
                }
            }
            dirty_ = true;
            any = true;
        }
    }
    if (!any || !dirty_) {
        return false;
    }
    // The scope changed, so the tree is stale: rebuilding is the preview's `apply_state`.
    rebuild();
    dirty_ = false;
    return true;
}

} // namespace tessera::compiler::codegen::cli
