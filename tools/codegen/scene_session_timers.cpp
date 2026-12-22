// SPDX-License-Identifier: MIT
//
// Sync effects and their timers in the preview session (ADR-104, issue #1526): a non-async
// `useEffect` body runs whole through the session's action path, and its `setTimeout` /
// `setInterval` / `useNow` arms real timers on the session's `ManualClock` + `TimerQueue` +
// `TimerHost` triple — the same stack `TestApp` wires, so preview and native agree. The
// evaluator keeps treating timer actions as no-ops (it stays scene-free); the session
// intercepts them here, walking the body the way the async runner walks one, so a prop call
// or a guard inside an effect body is the dispatch path's, not a second copy.
//
// Ordering, mirroring native `update_effects()` (emit_lifecycle.cpp): on a dependency change
// the previous run's cleanup runs first, then its timers are disarmed, then the new body
// runs; unmount does the same in reverse effect order. A timer callback runs its handler
// copy-on-success like a dispatch (`run_handler`), so a refused callback leaves no partial
// write and is reported by name in `unrun_`.
//
// `advance()` order (scene_session_effects.cpp): async runs resume first, then timers fire —
// the session has no completion queue, and the async runner is the older half whose budget
// accounting this shares. `RuntimeLoop::tick()` drains completions before timers; with no
// completion queue in the preview, resuming sleeps first is the same shape. One rebuild per
// advance, after every firing and resume.

#include "scene_session.hpp"
#include "scene_session_slots.hpp"

#include <algorithm>
#include <cmath>
#include <span>
#include <utility>

namespace tessera::compiler::codegen::cli {
namespace {

const ir::Handler* find_handler(const ir::Component& component, const std::string& id) {
    for (const ir::Handler& handler : component.handlers) {
        if (handler.id == id) {
            return &handler;
        }
    }
    return nullptr;
}

void collect_timer_ids(const std::vector<ir::Action>& actions, std::vector<std::string>& ids) {
    for (const ir::Action& action : actions) {
        if (action.kind == ir::ActionKind::StartTimer &&
            std::ranges::find(ids, action.target) == ids.end()) {
            ids.push_back(action.target);
        }
        ir::for_each_child_list(
            action, [&](const std::vector<ir::Action>& list) { collect_timer_ids(list, ids); });
    }
}

// Every `timer::<n>` call site `effect` can start, in handler order — the session's half of
// `effect_timer_ids` (emit_timers.cpp), which scopes the teardown disarms.
std::vector<std::string> effect_timer_ids(const ir::Component& component,
                                          const ir::Effect& effect) {
    std::vector<std::string> ids;
    if (const ir::Handler* handler = find_handler(component, effect.handler); handler != nullptr) {
        collect_timer_ids(handler->actions, ids);
    }
    return ids;
}

} // namespace

void PreviewSession::set_surface_paused(bool paused) noexcept {
    timer_host_.set_paused(paused);
}

bool PreviewSession::surface_paused() const noexcept {
    return timer_host_.paused();
}

std::size_t PreviewSession::pending_timers() const noexcept {
    return timers_.size();
}

std::size_t PreviewSession::pending_tasks() const noexcept {
    return effect_tasks_.size();
}

void PreviewSession::run_sync_effect_cleanup(std::size_t index) {
    if (!effect_deps_[index].active) {
        return;
    }
    effect_deps_[index].active = false;
    const ir::Effect& effect = component_.effects[index];
    // The cleanup body first, then the disarms — the generated teardown's order.
    if (!effect.cleanup.empty()) {
        const std::vector<ir::Param>* params = nullptr;
        const std::vector<ir::Action>* actions = nullptr;
        if (resolve_body(module_, component_, effect.cleanup, params, actions) &&
            actions != nullptr) {
            // Copy-on-success, as `run_handler` does: a refused cleanup leaves no partial write.
            eval::Scope before = scope_;
            if (run_actions(0, *actions)) {
                dirty_ = true;
            } else {
                scope_ = std::move(before);
                effect_failures_.push_back("the cleanup of effect `" + effect.id +
                                           "` did not run (an evaluator error or the budget)");
            }
        }
    }
    for (const std::string& id : effect_timer_ids(component_, effect)) {
        for (auto& [slot_id, slot] : timer_slots_) {
            if (slot_id == id) {
                timer_host_.disarm(slot);
            }
        }
    }
}

void PreviewSession::run_sync_effect(std::size_t index) {
    const ir::Effect& effect = component_.effects[index];
    const ir::Handler* handler = find_handler(component_, effect.handler);
    if (handler == nullptr) {
        effect_failures_.push_back("the effect `" + effect.id + "` has no handler");
        return;
    }
    std::string error;
    {
        const eval::Evaluator::Batch batch(evaluator_); // the whole body is one handler
        if (!run_timer_actions(index, handler->actions, error)) {
            effect_failures_.push_back(std::move(error));
        }
    }
    // The run is live whatever the body did after arming: its cleanup and timers are owed a
    // teardown on the next dependency change or unmount, exactly as generated code marks the
    // effect active before the body runs.
    effect_deps_[index].active = true;
}

bool PreviewSession::run_timer_actions(std::size_t effect, std::span<const ir::Action> actions,
                                       std::string& error) {
    eval::Scope& frame_scope = *frames_.front().scope;
    for (const ir::Action& action : actions) {
        if (action.kind == ir::ActionKind::If) {
            if (!action.guard) {
                error = "an `if` action of effect `" + component_.effects[effect].id +
                        "` has no condition";
                return false;
            }
            auto held = evaluator_.evaluate(*action.guard, frame_scope);
            if (!held || held->as_bool() == nullptr) {
                error = "the condition of effect `" + component_.effects[effect].id +
                        "` did not evaluate to a bool";
                return false;
            }
            if (!run_timer_actions(
                    effect, *held->as_bool() ? action.then_actions : action.else_actions, error)) {
                return false;
            }
            continue;
        }
        if (action.kind == ir::ActionKind::ForEach) {
            if (!action.value || action.item.empty()) {
                error = "a `forEach` action of effect `" + component_.effects[effect].id +
                        "` needs a source and an item";
                return false;
            }
            auto source = evaluator_.evaluate(*action.value, frame_scope);
            const eval::List* items = source ? source->as_list() : nullptr;
            if (items == nullptr) {
                error =
                    "the source of effect `" + component_.effects[effect].id + "` is not a list";
                return false;
            }
            const eval::List snapshot = *items;
            const auto outer = frame_scope.find(action.item);
            const std::optional<eval::Value> shadowed =
                outer != frame_scope.end() ? std::optional<eval::Value>(outer->second)
                                           : std::nullopt;
            bool ok = true;
            for (const eval::Value& item : snapshot) {
                frame_scope[action.item] = item;
                if (!run_timer_actions(effect, action.then_actions, error)) {
                    ok = false;
                    break;
                }
            }
            if (shadowed) {
                frame_scope[action.item] = *shadowed;
            } else {
                frame_scope.erase(action.item);
            }
            if (!ok) {
                return false;
            }
            continue;
        }
        if (action.guard) {
            auto held = evaluator_.evaluate(*action.guard, frame_scope);
            if (!held || held->as_bool() == nullptr) {
                error = "a guard of effect `" + component_.effects[effect].id +
                        "` did not evaluate to a bool";
                return false;
            }
            if (!*held->as_bool()) {
                continue;
            }
        }
        if (action.kind == ir::ActionKind::ClearTimer) {
            for (auto& [slot_id, slot] : timer_slots_) {
                if (slot_id == action.target) {
                    timer_host_.disarm(slot);
                }
            }
            continue;
        }
        if (action.kind == ir::ActionKind::StartTimer) {
            if (!action.value) {
                error = "a timer of effect `" + component_.effects[effect].id +
                        "` has no delay expression";
                return false;
            }
            auto delay = evaluator_.evaluate(*action.value, frame_scope);
            if (!delay || !delay->is_number()) {
                error = "the delay of a timer of effect `" + component_.effects[effect].id +
                        "` is not a number";
                return false;
            }
            const double delay_ms = delay->number();
            auto& slot = [&]() -> appfw::TimerSlot& {
                for (auto& [slot_id, owned] : timer_slots_) {
                    if (slot_id == action.target) {
                        return owned;
                    }
                }
                timer_slots_.emplace_back(action.target, appfw::TimerSlot{});
                return timer_slots_.back().second;
            }();
            if (action.method == "now") {
                // `useNow` (issue #1611): the cell takes the host clock now and on every
                // tick; a period of at most 0 reads once and arms nothing.
                const auto write_now = [this, &action]() {
                    if (eval::Scope& scope = *frames_.front().scope;
                        scope.find(action.result) != scope.end()) {
                        scope[action.result] = eval::Value::of_float(timer_host_.now_ms());
                    }
                };
                write_now();
                dirty_ = true;
                if (delay_ms > 0.0) {
                    (void)timer_host_.arm_interval(
                        slot, delay_ms, [write_now] { write_now(); }, action.keep_alive);
                } else {
                    timer_host_.disarm(slot);
                }
                continue;
            }
            const std::string callback = action.callback;
            const std::size_t owner = effect;
            auto fire = [this, callback, owner] { run_timer_callback(callback, owner); };
            const bool armed =
                action.method == "interval"
                    ? timer_host_.arm_interval(slot, delay_ms, std::move(fire), action.keep_alive)
                    : timer_host_.arm_timeout(slot, delay_ms, std::move(fire), action.keep_alive);
            if (!armed) {
                // Native: a refused arm leaves the slot disarmed and the effect continues.
                // A non-finite delay is the arm's own refusal; the queue being full is the
                // same shape. Neither fails the effect body.
                continue;
            }
            continue;
        }
        const std::span<const ir::Action> slice(&action, 1);
        if (!run_actions_slice(0, slice)) {
            error = "an action of effect `" + component_.effects[effect].id +
                    "` did not run (an evaluator error or the budget)";
            return false;
        }
        dirty_ = true;
    }
    return true;
}

void PreviewSession::run_timer_callback(const std::string& handler_id, std::size_t /*effect*/) {
    if (!charge_timer_firing()) {
        unrun_.push_back(handler_id);
        return;
    }
    const std::vector<ir::Param>* params = nullptr;
    const std::vector<ir::Action>* actions = nullptr;
    (void)params;
    if (!resolve_body(module_, component_, handler_id, params, actions) || actions == nullptr) {
        unrun_.push_back(handler_id);
        return;
    }
    if (params != nullptr && !params->empty()) {
        unrun_.push_back(handler_id);
        return;
    }
    // One budget per firing, reset here as `dispatch()` resets it per event; `run_handler`
    // runs copy-on-success, so a refused callback leaves no partial write.
    evaluator_.reset_steps();
    run_handler(handler_id, actions, 0);
}

bool PreviewSession::charge_timer_firing() {
    if (advance_budget_ >= options_.max_effect_runs) {
        effect_failures_.push_back("the effect run limit is spent");
        return false;
    }
    ++advance_budget_;
    return true;
}

} // namespace tessera::compiler::codegen::cli
