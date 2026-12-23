// SPDX-License-Identifier: MIT

#include "tessera/compiler/eval/task_runner.hpp"

#include <algorithm>
#include <span>

namespace tessera::compiler::eval {
namespace {

// The bound of a settled child's error text (ADR-124 decision 5, as the native runtime).
constexpr std::size_t kSettledErrorBytes = 256;

// What `value` reads on a rejected `allSettled` member (jsx-subset-v1-jsx section 12.3).
Value default_of(const std::string& type) {
    if (type == "string") {
        return Value::of_string(std::string());
    }
    if (type == "int") {
        return Value::of_int(0);
    }
    if (type == "float") {
        return Value::of_float(0.0);
    }
    if (type == "bool") {
        return Value::of_bool(false);
    }
    return Value::null();
}

Value settled(const std::expected<Value, std::string>& result, const std::string& type) {
    Record record;
    record.fields.push_back({"ok", Value::of_bool(result.has_value())});
    record.fields.push_back({"value", result ? *result : default_of(type)});
    record.fields.push_back(
        {"error",
         Value::of_string(result ? std::string() : result.error().substr(0, kSettledErrorBytes))});
    return Value::of_record(std::move(record));
}

using Bindings = std::vector<std::pair<std::string, Value>>;
using Shadowed = std::vector<std::pair<std::string, std::optional<Value>>>;

void bind_into(Scope& scope, const Bindings& bindings, Shadowed& shadowed) {
    for (const auto& [name, value] : bindings) {
        const auto previous = scope.find(name);
        shadowed.emplace_back(name, previous != scope.end() ? std::optional<Value>(previous->second)
                                                            : std::nullopt);
        scope[name] = value;
    }
}

void restore(Scope& scope, Shadowed& shadowed) {
    // Newest first, so a name bound twice ends with what it held before the first bind.
    for (auto it = shadowed.rbegin(); it != shadowed.rend(); ++it) {
        if (it->second) {
            scope[it->first] = std::move(*it->second);
        } else {
            scope.erase(it->first);
        }
    }
    shadowed.clear();
}

} // namespace

bool TaskRunner::start_handler(const ir::Component& component, Scope& scope,
                               std::span<const ir::Action> body, Scope* source) {
    for (const ir::Handler& handler : component.handlers) {
        // The whole body, not a step of it: a slice the runner hands back starts at the same place.
        if (!handler.async || handler.actions.data() != body.data() ||
            handler.actions.size() != body.size()) {
            continue;
        }
        TaskStart task{&scope, &handler, &handler.actions, {}};
        const Scope& values = source != nullptr ? *source : scope;
        for (const std::string& name : handler.captures) {
            if (const auto found = values.find(name); found != values.end()) {
                task.captures.emplace_back(name, found->second);
            }
        }
        (void)start(std::move(task));
        if (source != nullptr && source != &scope) {
            for (auto& [name, value] : *source) {
                if (const auto written = scope.find(name); written != scope.end()) {
                    value = written->second;
                }
            }
        }
        return true;
    }
    return false;
}

bool TaskRunner::start(TaskStart task) {
    const auto running = std::ranges::find_if(tasks_, [&](const Task& other) {
        return other.at.scope == task.scope && other.at.key == task.key;
    });
    if (running != tasks_.end()) {
        if (!ir::replaces_running_run(*task.body)) {
            ++ignored_;
            return false;
        }
        tasks_.erase(running);
    }
    tasks_.push_back(Task{std::move(task), 0, 0, {}, {}});
    (void)resume(tasks_.size() - 1);
    return true;
}

void TaskRunner::cancel(const Scope& scope, const void* key) {
    std::erase_if(tasks_,
                  [&](const Task& task) { return task.at.scope == &scope && task.at.key == key; });
}

bool TaskRunner::resume(std::size_t index) {
    // Out of the list while it runs: an action may start another task (a callback prop).
    Task task = std::move(tasks_[index]);
    tasks_.erase(tasks_.begin() + static_cast<std::ptrdiff_t>(index));
    if (!host_.task_scope_alive(*task.at.scope)) {
        return false;
    }
    Scope& scope = *task.at.scope;
    Shadowed shadowed;
    bind_into(scope, task.at.captures, shadowed);
    bind_into(scope, task.locals, shadowed);
    std::string error;
    Step step = Step::Done;
    {
        // One budget per resume, and its state writes commit together when it suspends or ends.
        evaluator_.reset_steps();
        const Evaluator::Batch batch(evaluator_);
        step = run_block(*task.at.body, task.next, task, error, true);
    }
    restore(scope, shadowed);
    if (step == Step::Suspended) {
        tasks_.insert(tasks_.begin() + static_cast<std::ptrdiff_t>(std::min(index, tasks_.size())),
                      std::move(task));
        return true;
    }
    if (step == Step::Failed) {
        failures_.push_back(std::move(error));
    }
    return false;
}

void TaskRunner::bind(Task& task, const std::string& name, Value value) {
    (*task.at.scope)[name] = value;
    const auto local = std::ranges::find(task.locals, name, &std::pair<std::string, Value>::first);
    if (local != task.locals.end()) {
        local->second = std::move(value);
    } else {
        task.locals.emplace_back(name, std::move(value));
    }
}

std::expected<Value, std::string> TaskRunner::call(const ir::Action& action, const Scope& scope) {
    std::vector<Value> args;
    args.reserve(action.args.size());
    for (const ir::ExprPtr& arg : action.args) {
        if (!arg) {
            return std::unexpected(std::string("missing argument"));
        }
        auto value = evaluator_.evaluate(*arg, scope);
        if (!value) {
            return std::unexpected(value.error().code + ": " + value.error().message);
        }
        args.push_back(std::move(*value));
    }
    return host_.request_service(action.target, action.callee, args);
}

TaskRunner::Step TaskRunner::run_block(const std::vector<ir::Action>& actions, std::size_t from,
                                       Task& task, std::string& error, bool top) {
    Scope& scope = *task.at.scope;
    for (std::size_t i = from; i < actions.size(); ++i) {
        const ir::Action& action = actions[i];
        if (action.kind == ir::ActionKind::Await && action.method == "sleep") {
            if (!top) {
                error = "`await sleep` inside `try` is not supported at design time";
                return Step::Failed;
            }
            std::optional<std::int32_t> delay;
            if (action.value) {
                if (const auto value = evaluator_.evaluate(*action.value, scope)) {
                    if (const std::int32_t* whole = value->as_int()) {
                        delay = *whole;
                    }
                }
            }
            if (!delay) {
                error = "the delay of `await sleep` is not an int";
                return Step::Failed;
            }
            task.next = i + 1;
            task.wake_at = now_ms_ + static_cast<std::uint64_t>(std::max(*delay, 0));
            return Step::Suspended;
        }
        Step step = Step::Done;
        if (action.kind == ir::ActionKind::Await && action.method == "fetch") {
            // Design time has no network: the step fails into the chain's `.catch`.
            error = "`fetch` does not run at design time";
            return Step::Failed;
        }
        if (action.kind == ir::ActionKind::CreateTask) {
            // `const t = svc.m()`: a fake service answers at once; `await t` reads the answer.
            task.started.emplace_back(action.result, call(action, scope));
        } else if (action.kind == ir::ActionKind::Await) {
            std::expected<Value, std::string> result = std::unexpected(std::string("no such task"));
            if (action.method == "task") {
                for (const auto& [name, value] : task.started) {
                    if (name == action.target) {
                        result = value;
                    }
                }
            } else {
                result = call(action, scope);
            }
            if (!result) {
                error = std::move(result.error());
                return Step::Failed;
            }
            if (!action.result.empty()) {
                bind(task, action.result, std::move(*result));
            }
        } else if (action.kind == ir::ActionKind::Join) {
            step = run_join(action, task, error);
        } else if (action.kind == ir::ActionKind::Try) {
            step = run_try(action, task, error);
        } else if (!host_.run_task_action(scope, action)) {
            error = "an action of an async body did not run (an evaluator error or the budget)";
            step = Step::Failed;
        }
        if (step == Step::Failed) {
            return step;
        }
    }
    return Step::Done;
}

// The children start together, so all of them are called before any result is read. With fake
// services they settle in order: `race` resolves to the first.
TaskRunner::Step TaskRunner::run_join(const ir::Action& join, Task& task, std::string& error) {
    std::vector<std::expected<Value, std::string>> results;
    results.reserve(join.then_actions.size());
    for (const ir::Action& child : join.then_actions) {
        results.push_back(call(child, *task.at.scope));
    }
    if (results.empty()) {
        return Step::Done;
    }
    if (join.method == "allSettled") {
        for (std::size_t i = 0; i < results.size(); ++i) {
            const ir::Action& child = join.then_actions[i];
            if (!child.result.empty()) {
                bind(task, child.result, settled(results[i], child.result_type));
            }
        }
        return Step::Done;
    }
    const bool race = join.method == "race";
    for (std::size_t i = 0; i < (race ? 1U : results.size()); ++i) {
        if (!results[i]) {
            error = std::move(results[i].error());
            return Step::Failed;
        }
        const std::string& name = race ? join.result : join.then_actions[i].result;
        if (!name.empty()) {
            bind(task, name, std::move(*results[i]));
        }
    }
    return Step::Done;
}

// `try { ... } catch (e) { ... } finally { ... }`: the catch variable is the error text; the
// finally body runs either way; an error nothing catches goes on to the host after it.
TaskRunner::Step TaskRunner::run_try(const ir::Action& action, Task& task, std::string& error) {
    std::string caught;
    bool failed = run_block(action.then_actions, 0, task, caught, false) == Step::Failed;
    if (failed && action.has_catch) {
        if (!action.result.empty()) {
            // The variable is the error text, and `e.message` reads the same text.
            bind(task, action.result, Value::of_string(caught));
            bind(task, action.result + ".message", Value::of_string(caught));
        }
        std::string again;
        failed = run_block(action.catch_actions, 0, task, again, false) == Step::Failed;
        caught = std::move(again);
    }
    std::string last;
    const bool finally_failed =
        run_block(action.finally_actions, 0, task, last, false) == Step::Failed;
    if (failed || finally_failed) {
        error = failed ? std::move(caught) : std::move(last);
        return Step::Failed;
    }
    return Step::Done;
}

} // namespace tessera::compiler::eval
