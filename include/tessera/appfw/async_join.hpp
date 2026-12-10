// SPDX-License-Identifier: MIT
//
// The runtime half of `Promise.all` / `Promise.race` / `Promise.allSettled` in a compiled async
// handler (ADR-124 decision 2, issue #1571 slice 6). A join is ONE step of the handler task: the
// generated coroutine starts the child service calls together under the run's token and awaits
// `runtime::when_all` / `runtime::when_any_value` over them, so the children are the run's
// children (cancelled with it) and nothing here owns a task of its own.
//
//   * `settle` turns a child's failure into a value (`Settled<T>`, the `allSettled` record
//     `{ ok, value, error }`); cancellation still passes through, so a cancelled run never
//     reaches its next setter.
//   * `JoinScope` is the token a `race` gives its children: a token linked to the run's, cancelled
//     once the winner resolved (and, on any exit, by the destructor), so the losers end promptly.
//     The run's own token is never touched.
//
// Included by `async_effect_host.hpp`, the header every component with an async handler already
// includes.

#pragma once

#include "tessera/runtime/async.hpp"
#include "tessera/runtime/combinators.hpp"
#include "tessera/runtime/task.hpp"
#include "tessera/runtime/task_context.hpp"

#include <exception>
#include <string>
#include <utility>

namespace tessera::appfw {

// What one `allSettled` child resolved to. `value` is a default-constructed T and `error` is empty
// where they do not apply: read `ok` first. (ADR-124 decision 3 names them `T | null` and
// `string | null`; V1 slice 6 keeps the optional-free form, see docs/specs/jsx-subset-v1-jsx.md.)
template<typename T> struct Settled {
    bool ok = false;
    T value{};
    std::string error;
};

// Longest error text a settled child keeps (the `AsyncError` message bound, ADR-124 decision 5).
inline constexpr std::size_t kSettledErrorBytes = 256;

template<typename T>
[[nodiscard]] runtime::Task<Settled<T>> settle(runtime::TaskContext context,
                                               runtime::Task<T> child) {
    (void)context;
    Settled<T> settled;
    std::string failure;
    bool failed = false;
    try {
        settled.value = co_await std::move(child);
        settled.ok = true;
    } catch (const runtime::TaskCancelled&) {
        throw;
    } catch (const std::exception& error) {
        failed = true;
        failure = error.what();
    } catch (...) {
        failed = true;
        failure = "unknown error";
    }
    if (failed) {
        settled.error = failure.substr(0, kSettledErrorBytes);
    }
    co_return settled;
}

// `Promise.all`: `when_all` that rejects with the first failure itself (JavaScript's rule, and the
// text the error route shows) instead of the aggregate. Every child still runs to completion.
template<typename... Ts>
[[nodiscard]] runtime::Task<runtime::WhenAllResult<Ts...>> join_all(runtime::TaskContext context,
                                                                    runtime::Task<Ts>... children) {
    std::exception_ptr first;
    try {
        co_return co_await runtime::when_all(context, std::move(children)...);
    } catch (const runtime::TaskAggregateError& aggregate) {
        first = aggregate.first();
    }
    std::rethrow_exception(first);
}

class JoinScope {
public:
    explicit JoinScope(const runtime::TaskContext& parent)
        : source_(runtime::CancellationSource::linked(parent.token)),
          context_(parent) {
        context_.token = source_.token();
    }
    ~JoinScope() {
        source_.cancel();
    }
    JoinScope(const JoinScope&) = delete;
    JoinScope& operator=(const JoinScope&) = delete;

    // The context the children are created with.
    [[nodiscard]] const runtime::TaskContext& context() const noexcept {
        return context_;
    }
    // The winner resolved: end the losers.
    void cancel() {
        source_.cancel();
    }

private:
    runtime::CancellationSource source_;
    runtime::TaskContext context_;
};

} // namespace tessera::appfw
