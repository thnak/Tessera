// SPDX-License-Identifier: MIT
//
// The preview session's async effects (ADR-104, jsx-subset-v1-jsx.md section 12.2): the one
// place TSX can await a service call and read its result, or sleep and resume later. The
// lowering already produces the actions (`Await` with `method` `call` or `sleep`, and `Try`);
// the evaluator treats them as no-ops, so the session runs them: a step boundary is a
// suspended task resumed by `advance()`, an awaited call goes through
// `Options::service_request` and binds its result to a local of the later actions.
//
// This is the GenUi spike's runner (`tools/poc/genui_spike/genui_effects.cpp`) moved home:
// same semantics against the session's frame scopes instead of the spike's single scope.
// Writes before a suspension point stay applied when a run later fails — there is no snapshot
// to restore across a resume — but the run's locals are always erased, and a cancelled run
// never reaches its next setter.

#include "scene_session.hpp"
#include "scene_session_slots.hpp"

#include <algorithm>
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

} // namespace

void PreviewSession::start_effects() {
    if (!built_ || in_effect_drive_) {
        return;
    }
    const ir::Component& component = component_;
    if (effect_deps_.size() != component.effects.size()) {
        effect_deps_.assign(component.effects.size(), PreviewEffectDeps{});
    }
    // Frame 0 is the root: its scope is `scope_`, and `frames_[0].scope` points at it.
    eval::Scope& root_scope = *frames_.front().scope;
    for (std::size_t index = 0; index < component.effects.size(); ++index) {
        const ir::Effect& effect = component.effects[index];
        if (!effect.async) {
            continue;
        }
        std::vector<eval::Value> now;
        now.reserve(effect.deps.size());
        for (const std::string& dep : effect.deps) {
            const auto found = root_scope.find(dep);
            now.push_back(found != root_scope.end() ? found->second : eval::Value::null());
        }
        PreviewEffectDeps& last = effect_deps_[index];
        if (last.values && last.values->size() == now.size() &&
            std::ranges::equal(*last.values, now, [](const eval::Value& a, const eval::Value& b) {
                return eval::identical(a, b);
            })) {
            continue;
        }
        last.values = now;
        // A changed dependency cancels the run in flight: it never reaches its next setter.
        for (std::size_t at = 0; at < effect_tasks_.size();) {
            if (effect_tasks_[at].effect == index) {
                for (const std::string& local : effect_tasks_[at].locals) {
                    root_scope.erase(local);
                }
                effect_tasks_.erase(effect_tasks_.begin() + static_cast<std::ptrdiff_t>(at));
            } else {
                ++at;
            }
        }
        if (++effect_runs_ > options_.max_effect_runs) {
            effect_failures_.push_back("the effect run limit is spent");
            continue;
        }
        effect_tasks_.push_back(PreviewEffectTask{index, 0, 0, 0, {}});
        drive_effect(effect_tasks_.size() - 1);
    }
}

void PreviewSession::drive_effect(std::size_t task_index) {
    PreviewEffectTask& task = effect_tasks_[task_index];
    const ir::Handler* handler = find_handler(component_, component_.effects[task.effect].handler);
    std::string error;
    EffectFlow flow = EffectFlow::Done;
    const bool was_driving = in_effect_drive_;
    in_effect_drive_ = true;
    if (handler == nullptr) {
        flow = EffectFlow::Failed;
        error = "the effect has no handler";
    } else {
        // One budget per drive, reset here as `dispatch()` resets it per event.
        evaluator_.reset_steps();
        flow = run_effect_block(handler->actions, task.next, task, error, true);
    }
    in_effect_drive_ = was_driving;
    if (flow == EffectFlow::Suspended) {
        return;
    }
    if (flow == EffectFlow::Failed) {
        effect_failures_.push_back(std::move(error));
    }
    eval::Scope& frame_scope = *frames_[task.frame].scope;
    for (const std::string& local : task.locals) {
        frame_scope.erase(local);
    }
    effect_tasks_.erase(effect_tasks_.begin() + static_cast<std::ptrdiff_t>(task_index));
}

void PreviewSession::cancel_effects() {
    if (!frames_.empty()) {
        for (const PreviewEffectTask& task : effect_tasks_) {
            eval::Scope& frame_scope =
                task.frame < frames_.size() ? *frames_[task.frame].scope : scope_;
            for (const std::string& local : task.locals) {
                frame_scope.erase(local);
            }
        }
    }
    effect_tasks_.clear();
}

void PreviewSession::advance(std::uint64_t ms) {
    effect_now_ms_ += ms;
    // Bound every drive this call makes (starts included, via the rebuild `start_effects`
    // a resumed setter may trigger): a task that re-sleeps 0 forever stops at the same
    // run limit a dependency loop stops at, rather than spinning inside one advance.
    std::size_t drives = 0;
    bool rebuilt = false;
    for (std::size_t at = 0; at < effect_tasks_.size();) {
        if (effect_tasks_[at].wake_at > effect_now_ms_) {
            ++at;
            continue;
        }
        if (++drives > options_.max_effect_runs) {
            effect_failures_.push_back("the effect run limit is spent");
            break;
        }
        const std::size_t before = effect_tasks_.size();
        drive_effect(at);
        if (effect_tasks_.size() == before) {
            ++at; // suspended again (its wake is in the future, or the drive bound hit)
        }
        // A setter that landed marks the tree stale: rebuild once, after every due run, so
        // a scripted advance observes one consistent frame (the spike flushes per resume).
        if (dirty_ && !rebuilt) {
            rebuilt = true;
            dirty_ = false;
            rebuild();
        }
    }
    if (dirty_ && !rebuilt) {
        rebuild();
    }
}

PreviewSession::EffectFlow PreviewSession::run_effect_block(const std::vector<ir::Action>& actions,
                                                            std::size_t from,
                                                            PreviewEffectTask& task,
                                                            std::string& error, bool top) {
    eval::Scope& frame_scope = *frames_[task.frame].scope;
    for (std::size_t i = from; i < actions.size(); ++i) {
        const ir::Action& action = actions[i];
        if (action.kind == ir::ActionKind::Await && action.method == "sleep") {
            if (!top) {
                error = "`await sleep` inside `try` is not supported by the preview session";
                return EffectFlow::Failed;
            }
            auto delay = action.value ? evaluator_.evaluate(*action.value, frame_scope)
                                      : std::unexpected(eval::EvalError{"", "no delay"});
            const std::int32_t* whole = delay ? delay->as_int() : nullptr;
            if (whole == nullptr) {
                error = "the delay of `await sleep` is not an int";
                return EffectFlow::Failed;
            }
            task.next = i + 1;
            task.wake_at = effect_now_ms_ + static_cast<std::uint64_t>(std::max(*whole, 0));
            return EffectFlow::Suspended;
        }
        if (action.kind == ir::ActionKind::Await) {
            std::vector<eval::Value> args;
            args.reserve(action.args.size());
            for (const ir::ExprPtr& arg : action.args) {
                auto value = arg ? evaluator_.evaluate(*arg, frame_scope)
                                 : std::unexpected(eval::EvalError{"", "missing argument"});
                if (!value) {
                    error = value.error().code + ": " + value.error().message;
                    return EffectFlow::Failed;
                }
                args.push_back(std::move(*value));
            }
            auto result =
                options_.service_request
                    ? options_.service_request(action.target, action.callee, args)
                    : std::unexpected(std::string("no service request function is installed"));
            if (!result) {
                error = std::move(result.error());
                return EffectFlow::Failed;
            }
            if (!action.result.empty()) {
                frame_scope[action.result] = std::move(*result);
                task.locals.push_back(action.result);
            }
            continue;
        }
        if (action.kind == ir::ActionKind::Try) {
            if (run_effect_try(action, task, error) == EffectFlow::Failed) {
                return EffectFlow::Failed;
            }
            continue;
        }
        // Every other action runs through the session's own path (one evaluator run of
        // one action), so prop sinks and the budget are the dispatch path's, not a second copy.
        const std::span<const ir::Action> slice(actions.data() + i, 1);
        if (!run_actions_slice(task.frame, slice)) {
            error = "an action of the effect body did not run (an evaluator error or the budget)";
            return EffectFlow::Failed;
        }
        dirty_ = true;
    }
    return EffectFlow::Done;
}

// `try { ... } catch (e) { ... } finally { ... }`: the catch variable is the error text, a string;
// the finally body runs either way; an error nothing catches goes on to the host after it.
PreviewSession::EffectFlow PreviewSession::run_effect_try(const ir::Action& action,
                                                          PreviewEffectTask& task,
                                                          std::string& error) {
    eval::Scope& frame_scope = *frames_[task.frame].scope;
    std::string caught;
    bool failed =
        run_effect_block(action.then_actions, 0, task, caught, false) == EffectFlow::Failed;
    if (failed && action.has_catch) {
        if (!action.result.empty()) {
            frame_scope[action.result] = eval::Value::of_string(caught);
            task.locals.push_back(action.result);
        }
        std::string again;
        failed =
            run_effect_block(action.catch_actions, 0, task, again, false) == EffectFlow::Failed;
        caught = std::move(again);
    }
    std::string last;
    const bool finally_failed =
        run_effect_block(action.finally_actions, 0, task, last, false) == EffectFlow::Failed;
    if (failed || finally_failed) {
        error = failed ? std::move(caught) : std::move(last);
        return EffectFlow::Failed;
    }
    return EffectFlow::Done;
}

} // namespace tessera::compiler::codegen::cli
