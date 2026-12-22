// SPDX-License-Identifier: MIT
//
// The async effects of a sandbox instance (ADR-104, docs/specs/jsx-subset-v1-jsx.md section 12.2):
// the one place TSX can await a service call and read its result. The lowering already produces the
// actions (`Await` with `method` `call` or `sleep`, and `Try`); the evaluator treats them as
// no-ops, so the instance runs them: a step boundary is a suspended task resumed by `advance`, an
// awaited call goes through the service channel (grant, per-frame budget, call log) and binds its
// result to a local of the later actions.

#include "genui_instance.hpp"

#include <algorithm>
#include <span>
#include <utility>

namespace tessera::genui_spike {
namespace {

const compiler::ir::Handler* find_handler(const compiler::ir::Component& component,
                                          const std::string& id) {
    const auto found = std::ranges::find(component.handlers, id, &compiler::ir::Handler::id);
    return found == component.handlers.end() ? nullptr : &*found;
}

} // namespace

void Instance::start_effects() {
    const compiler::ir::Component& component = unit_->selected();
    if (effect_deps_.size() != component.effects.size()) {
        effect_deps_.assign(component.effects.size(), std::nullopt);
    }
    for (std::size_t index = 0; index < component.effects.size(); ++index) {
        const compiler::ir::Effect& effect = component.effects[index];
        if (!effect.async) {
            continue;
        }
        std::vector<eval::Value> now;
        for (const std::string& dep : effect.deps) {
            const auto found = scope_.find(dep);
            now.push_back(found != scope_.end() ? found->second : eval::Value::null());
        }
        const auto& last = effect_deps_[index];
        if (last && last->size() == now.size() &&
            std::ranges::equal(*last, now, [](const eval::Value& a, const eval::Value& b) {
                return eval::identical(a, b);
            })) {
            continue;
        }
        effect_deps_[index] = std::move(now);
        // A changed dependency cancels the run in flight: the task checks its token before every
        // resume, so a cancelled run never reaches its next setter.
        for (std::size_t at = 0; at < tasks_.size();) {
            if (tasks_[at].effect == index) {
                for (const std::string& local : tasks_[at].locals) {
                    scope_.erase(local);
                }
                tasks_.erase(tasks_.begin() + static_cast<std::ptrdiff_t>(at));
            } else {
                ++at;
            }
        }
        if (++effect_runs_ > options_.limits.max_effect_runs) {
            effect_failures_.push_back("the effect run limit is spent");
            continue;
        }
        tasks_.push_back(EffectTask{index, 0, 0, {}});
        drive(tasks_.size() - 1);
    }
}

void Instance::drive(std::size_t task_index) {
    EffectTask& task = tasks_[task_index];
    const compiler::ir::Component& component = unit_->selected();
    const compiler::ir::Handler* handler =
        find_handler(component, component.effects[task.effect].handler);
    std::string error;
    Flow flow = Flow::Done;
    if (handler == nullptr) {
        flow = Flow::Failed;
        error = "the effect has no handler";
    } else {
        evaluator_.reset_steps();
        // One resume is one handler: its state writes commit together when it suspends or ends.
        const eval::Evaluator::Batch batch(evaluator_);
        flow = run_block(handler->actions, task.next, task, error, true);
    }
    if (flow == Flow::Suspended) {
        return;
    }
    if (flow == Flow::Failed) {
        effect_failures_.push_back(std::move(error));
    }
    for (const std::string& local : task.locals) {
        scope_.erase(local);
    }
    tasks_.erase(tasks_.begin() + static_cast<std::ptrdiff_t>(task_index));
}

void Instance::cancel_effects() {
    for (const EffectTask& task : tasks_) {
        for (const std::string& local : task.locals) {
            scope_.erase(local);
        }
    }
    tasks_.clear();
}

void Instance::advance(std::uint64_t ms) {
    now_ms_ += ms;
    for (std::size_t at = 0; at < tasks_.size();) {
        if (tasks_[at].wake_at > now_ms_) {
            ++at;
            continue;
        }
        const std::size_t before = tasks_.size();
        drive(at);
        if (tasks_.size() == before) {
            ++at; // suspended again
        }
    }
}

Instance::Flow Instance::run_block(const std::vector<compiler::ir::Action>& actions,
                                   std::size_t from, EffectTask& task, std::string& error,
                                   bool top) {
    for (std::size_t i = from; i < actions.size(); ++i) {
        const compiler::ir::Action& action = actions[i];
        if (action.kind == compiler::ir::ActionKind::Await && action.method == "sleep") {
            if (!top) {
                error = "`await sleep` inside `try` is not supported by the sandbox";
                return Flow::Failed;
            }
            auto delay = action.value ? evaluator_.evaluate(*action.value, scope_)
                                      : std::unexpected(eval::EvalError{"", "no delay"});
            const std::int32_t* whole = delay ? delay->as_int() : nullptr;
            if (whole == nullptr) {
                error = "the delay of `await sleep` is not an int";
                return Flow::Failed;
            }
            task.next = i + 1;
            task.wake_at = now_ms_ + static_cast<std::uint64_t>(std::max(*whole, 0));
            return Flow::Suspended;
        }
        if (action.kind == compiler::ir::ActionKind::Await) {
            std::vector<eval::Value> args;
            for (const compiler::ir::ExprPtr& arg : action.args) {
                auto value = arg ? evaluator_.evaluate(*arg, scope_)
                                 : std::unexpected(eval::EvalError{"", "missing argument"});
                if (!value) {
                    error = value.error().code + ": " + value.error().message;
                    return Flow::Failed;
                }
                args.push_back(std::move(*value));
            }
            auto result = options_.channel != nullptr
                              ? options_.channel->request(*this, action.target, action.callee, args)
                              : std::unexpected(std::string("no service channel is installed"));
            if (!result) {
                error = std::move(result.error());
                return Flow::Failed;
            }
            if (!action.result.empty()) {
                scope_[action.result] = std::move(*result);
                task.locals.push_back(action.result);
            }
            continue;
        }
        if (action.kind == compiler::ir::ActionKind::Try) {
            if (run_try(action, task, error) == Flow::Failed) {
                return Flow::Failed;
            }
            continue;
        }
        if (auto ran = evaluator_.run(std::span<const compiler::ir::Action>(&action, 1), scope_);
            !ran) {
            error = ran.error().code + ": " + ran.error().message;
            return Flow::Failed;
        }
        dirty_ = true;
    }
    return Flow::Done;
}

// `try { ... } catch (e) { ... } finally { ... }`: the catch variable is the error text, a string;
// the finally body runs either way; an error nothing catches goes on to the host after it.
Instance::Flow Instance::run_try(const compiler::ir::Action& action, EffectTask& task,
                                 std::string& error) {
    std::string caught;
    bool failed = run_block(action.then_actions, 0, task, caught, false) == Flow::Failed;
    if (failed && action.has_catch) {
        if (!action.result.empty()) {
            scope_[action.result] = eval::Value::of_string(caught);
            task.locals.push_back(action.result);
        }
        std::string again;
        failed = run_block(action.catch_actions, 0, task, again, false) == Flow::Failed;
        caught = std::move(again);
    }
    std::string last;
    const bool finally_failed =
        run_block(action.finally_actions, 0, task, last, false) == Flow::Failed;
    if (failed || finally_failed) {
        error = failed ? std::move(caught) : std::move(last);
        return Flow::Failed;
    }
    return Flow::Done;
}

} // namespace tessera::genui_spike
