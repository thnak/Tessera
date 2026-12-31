// SPDX-License-Identifier: MIT

#pragma once

// What the design-time hosts run a handler task with (ADR-104 async effects, ADR-124 async
// handlers and promise chains): the evaluator treats `await`, `try` and a `Promise` join as
// no-ops, so a host that wants their effect hands the action list to this runner. Services are
// synchronous fakes (a request returns its value or its error text at once); `await sleep` is
// the only suspension, resumed by `advance()`. One runner for the preview session and the GenUi
// sandbox, so the two cannot drift from each other.

#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/ir/action.hpp"
#include "tessera/compiler/ir/module.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::eval {

// The host's side of a run. A run is owned by one component instance, named by the address of its
// state scope, which outlives the rebuilds of the tree.
class TaskHost {
public:
    TaskHost() = default;
    TaskHost(const TaskHost&) = delete;
    TaskHost& operator=(const TaskHost&) = delete;
    TaskHost(TaskHost&&) = delete;
    TaskHost& operator=(TaskHost&&) = delete;

    // Whether the instance that owns `scope` still exists; a run of a gone one is dropped.
    [[nodiscard]] virtual bool task_scope_alive(const Scope& scope) const = 0;
    // One ordinary action (a setter, a service call, a callback prop) through the host's own path.
    [[nodiscard]] virtual bool run_task_action(Scope& scope, const ir::Action& action) = 0;
    // An awaited service call: its value, or the refusal or error text.
    [[nodiscard]] virtual std::expected<Value, std::string>
    request_service(const std::string& target, const std::string& method,
                    const std::vector<Value>& args) = 0;
    // A host that cannot answer at once (a real service on a completion queue) returns a
    // placeholder above and a non-zero ticket here; the run suspends until `poll_service` has
    // the answer for that ticket. Fake services never do.
    [[nodiscard]] virtual std::uint64_t take_pending() {
        return 0;
    }
    [[nodiscard]] virtual std::optional<std::expected<Value, std::string>>
    poll_service(std::uint64_t /*ticket*/) {
        return std::nullopt;
    }

protected:
    ~TaskHost() = default;
};

// One start of a task. `key` is the call site (the effect or the handler in the IR): with the
// scope it is the async slot of ADR-124 decision 1.
struct TaskStart {
    Scope* scope = nullptr;
    const void* key = nullptr;
    const std::vector<ir::Action>* body = nullptr;
    // Names the body reads that are not state (the loop item of a row handler), bound while it
    // runs.
    std::vector<std::pair<std::string, Value>> captures;
    // The keys of the resources this body reads (`stale_keys`, ADR-124 decision 1.7): a run whose
    // keys changed while it waited is dropped.
    std::vector<const ir::Expr*> keys{};
};

// The key expressions of the resources the calls of `body` read, for `TaskStart::keys`.
[[nodiscard]] std::vector<const ir::Expr*> stale_keys(const ir::Component& component,
                                                      const std::vector<ir::Action>& body);

class TaskRunner {
public:
    TaskRunner(Evaluator& evaluator, TaskHost& host)
        : evaluator_(evaluator),
          host_(host) {}

    // The hosts' one hook for events: when `body` is the body of an `async` handler of
    // `component`, starts it on `scope` and returns true; false leaves it to the caller. The
    // handler's captures are read from `source`, and `source` (a copy the caller assigns back
    // afterwards) is brought up to what the run wrote.
    bool start_handler(const ir::Component& component, Scope& scope,
                       std::span<const ir::Action> body, Scope* source);
    // Cancels a run in the same slot, then runs the body to its first suspension. False when
    // the body did not replace it: a run is in flight and the body holds a non-idempotent call
    // (ADR-124 decision 12), counted in `ignored()`.
    bool start(TaskStart task);
    // Drops the run in this slot; it never reaches its next setter.
    void cancel(const Scope& scope, const void* key);
    void cancel_all() {
        tasks_.clear();
    }
    // Resumes the runs whose pending service calls have answered. True when one ran.
    bool poll();
    // Moves the clock and resumes the runs whose delay elapsed. `charge` is asked before each
    // resume; false leaves the rest suspended (a host's per-call run budget).
    template<typename Charge> void advance(std::uint64_t ms, Charge&& charge) {
        now_ms_ += ms;
        for (std::size_t at = 0; at < tasks_.size();) {
            if (!tasks_[at].waiting.empty() || tasks_[at].wake_at > now_ms_) {
                ++at;
                continue;
            }
            if (!charge()) {
                return;
            }
            if (!resume(at)) {
                continue; // the run ended: `at` is the next one
            }
            ++at;
        }
    }

    [[nodiscard]] std::size_t pending() const noexcept {
        return tasks_.size();
    }
    [[nodiscard]] std::size_t ignored() const noexcept {
        return ignored_;
    }
    // Runs dropped because a resource key they read changed while they waited.
    [[nodiscard]] std::size_t stale_dropped() const noexcept {
        return stale_dropped_;
    }
    // The error text of every run that ended on a failure nothing caught.
    [[nodiscard]] const std::vector<std::string>& failures() const noexcept {
        return failures_;
    }
    void fail(std::string error) {
        failures_.push_back(std::move(error));
    }

private:
    enum class Step : std::uint8_t { Done, Suspended, Failed };
    // One service call: its answer, or the ticket the host answers it under later.
    struct Call {
        std::expected<Value, std::string> result;
        std::uint64_t ticket = 0;
    };
    // Where a run suspended inside a `try` resumes.
    struct TryFrame {
        std::size_t index = 0;
        std::uint8_t phase = 0; // 0 body, 1 catch, 2 finally
        bool failed = false;
        std::string error;
    };
    struct Task {
        TaskStart at;
        std::size_t next = 0;
        std::uint64_t wake_at = 0;
        // Awaited results and catch variables, then the `Task<T>` locals not yet awaited.
        std::vector<std::pair<std::string, Value>> locals;
        std::vector<std::pair<std::string, Call>> started;
        // The calls of the action at `next`, while one of them is unanswered.
        std::vector<Call> waiting{};
        std::vector<TryFrame> tries{}; // innermost first
        // The values of `at.keys` when the run last stopped, after its own writes.
        std::vector<Value> key_values{};
    };

    [[nodiscard]] std::vector<Value> read_keys(const Task& task) const;

    // Drives the run at `index` once. False when it ended and left the list.
    bool resume(std::size_t index);
    [[nodiscard]] Step run_block(const std::vector<ir::Action>& actions, std::size_t from,
                                 Task& task, std::string& error, bool top);
    [[nodiscard]] Step run_try(const ir::Action& action, Task& task, std::string& error);
    [[nodiscard]] Step run_join(const ir::Action& join, Task& task, std::string& error);
    [[nodiscard]] Call call(const ir::Action& action, const Scope& scope);
    // The answers of the calls of an `await` or a join, or nullopt while the run has to wait.
    [[nodiscard]] static bool ready(std::vector<Call>& calls, bool race);
    void bind(Task& task, const std::string& name, Value value);

    Evaluator& evaluator_;
    TaskHost& host_;
    std::vector<Task> tasks_;
    std::vector<std::string> failures_;
    std::uint64_t now_ms_ = 0;
    std::size_t ignored_ = 0;
    std::size_t stale_dropped_ = 0;
};

} // namespace tessera::compiler::eval
