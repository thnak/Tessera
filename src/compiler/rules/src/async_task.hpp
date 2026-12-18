// SPDX-License-Identifier: MIT

// Task<T> locals in async effects and handlers (issue #1524, ADR-104 decision 2):
//
//   const pending = api.load(id);       // binds a lazy Task<string>
//   const name = await pending;          // awaits it once
//
// The call shape helpers are shared with `service.cpp`, `arrows_effects.cpp` and
// `async_handler.cpp`, so every pass recognises the same surface and only `check_async_tasks`
// decides whether the task local is placed and consumed correctly.

#pragma once

#include "reporter.hpp"

namespace tessera::compiler::rules::arrow_detail {

// The manifest method of `call` when it is a call of an async method of a `useService` binding,
// else null.
[[nodiscard]] const services::ManifestMethod* async_service_method(const Context& ctx,
                                                                   const jsx::Expr& call);

// `const name = svc.asyncMethod(args)` in an async body: a simple const (no array pattern) whose
// initializer is a direct call of an async service method.
[[nodiscard]] bool is_task_binding_statement(const Context& ctx, const jsx::Expr& statement);

// `await pending` or `const name = await pending`: the awaited operand is a plain identifier.
// Whether `pending` is a declared task local is `check_async_tasks`'s decision.
[[nodiscard]] bool is_awaited_identifier_statement(const jsx::Expr& statement);
// The identifier `await pending` awaits, or empty when the statement is not that form.
[[nodiscard]] std::string_view awaited_identifier_name(const jsx::Expr& statement);

} // namespace tessera::compiler::rules::arrow_detail

namespace tessera::compiler::rules {

// Checks every task local of the component's async effect bodies and async handler arrows: it
// must be declared before its one await, inside the top level or a try body, awaited exactly once,
// and not read as a value anywhere else. A task that returns no value cannot be bound by `const`.
void check_async_tasks(Context& ctx);

} // namespace tessera::compiler::rules
