// SPDX-License-Identifier: MIT

// ADR-104 decision 2 (issue #1524): the C++ of an async effect (`useAsyncEffect`).
//
// The effect's handler becomes a member coroutine `tessera::runtime::Task<void> handler_N(
// TaskContext)`, split at its `await` actions: the actions between two awaits are the ordinary
// handler statements, followed by the `apply_state()` / `schedule_update()` any handler ends with,
// and an `await sleep(ms)` is a `co_await` of `runtime::delay` on the run's context, so it shares
// the timers' clock and pause and ends promptly when the run is cancelled. One
// `tessera::appfw::AsyncEffectSlot` member per effect holds the run's cancellation unit; the effect
// runs through the `AsyncEffectHost` the component resolved at mount (the implicit
// `svc::async_effect_host` requirement the lowering adds). A cleanup, a dependency change and
// unmount cancel the run. A component with no async effect emits not one byte of this.

#pragma once

#include "core/codegen_internal.hpp"
#include "events/emit_handler_captures.hpp"

#include <span>
#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

// True when the handler `handler_id` is the body of an async effect of the component.
[[nodiscard]] bool is_async_effect_handler(const ir::Component& component,
                                           const std::string& handler_id);

// ADR-124: the handler is an async *event* handler (an async arrow or a chain): the event calls a
// starter with the usual handler signature, which spawns the `_run` coroutine under the host.
[[nodiscard]] bool is_async_event_handler(const ir::Component& component,
                                          const ir::Handler& handler);
// Name and parameters of an async handler's coroutine: `handler_1_run(...)` of an event handler,
// `handler_1(...)` of an effect body. An event handler's own values come first
// (emit_async_params.hpp), the render-time copies of what it reads last.
[[nodiscard]] std::string async_run_signature(const ir::Component& component,
                                              const ir::Handler& handler,
                                              const HandlerCaptureTable& captures,
                                              std::span<const ir::RecordType> records);
// Whether the component has an async event handler (so it owns slots to cancel at unmount).
[[nodiscard]] bool has_async_handlers(const ir::Component& component);
// The statements that cancel the run of every async event handler; emitted at unmount, so a late
// result never reaches a setter (ADR-124).
void emit_async_handler_cancels(CppWriter& writer, const ir::Component& component);
// The body of the starter: latest wins for an idempotent handler, ignore-while-running otherwise.
[[nodiscard]] bool emit_async_handler_starter(CppWriter& writer, const ir::Component& component,
                                              const ir::Handler& handler,
                                              const HandlerCaptureTable& captures,
                                              std::span<const ir::RecordType> records);

// The private `AsyncEffectSlot` fields, one per async effect and async event handler.
void emit_async_effect_fields(CppWriter& writer, const ir::Component& component);

// The statements that cancel the run of `effect`. Empty for an effect that is not async. Each is
// safe to run when the effect never started or its run already finished.
[[nodiscard]] std::vector<std::string> async_cancel_lines(const ir::Component& component,
                                                          const ir::Effect& effect);

// What ends one run of `effect` besides its cleanup: the timers it started are disarmed (ADR-104)
// and an async run is cancelled, so a changed dependency or unmount leaves nothing of the old run.
[[nodiscard]] std::vector<std::string> effect_teardown_lines(const ir::Component& component,
                                                             const ir::Effect& effect);

// The statement block that starts a run of `effect`: begin a run on its slot and spawn the
// coroutine under the host. A bare harness that never attached an `AsyncEffectHost` runs nothing.
[[nodiscard]] std::vector<std::string> async_start_lines(const ir::Component& component,
                                                         const ir::Effect& effect);

// The coroutine definition of an async effect's handler.
[[nodiscard]] bool emit_async_handler(CppWriter& writer, const ir::Component& component,
                                      const ir::Handler& handler,
                                      const HandlerCaptureTable& captures,
                                      std::span<const ir::RecordType> records, bool has_update,
                                      std::string& error);

} // namespace tessera::compiler::codegen::internal
