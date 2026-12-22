// SPDX-License-Identifier: MIT

// ADR-104 (issue #1526): the C++ of the timers an effect starts with `setTimeout` / `setInterval`.
//
// One `tessera::appfw::TimerSlot` member per call site; the `startTimer` action arms it through the
// `TimerHost` the component resolved at mount (the implicit `svc::timer_host` requirement the
// lowering adds), and the effect's cleanup path, its dependency change and unmount disarm it. A
// component with no timer emits not one byte of this.

#pragma once

#include "core/codegen_internal.hpp"

#include <span>
#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

// The `timer::<n>` call sites the effect `effect` starts, in source order.
[[nodiscard]] std::vector<std::string> effect_timer_ids(const ir::Component& component,
                                                        const ir::Effect& effect);

// True when any effect of the component starts a timer.
[[nodiscard]] bool uses_timers(const ir::Component& component);

// The private `TimerSlot` fields, one per call site.
void emit_timer_fields(CppWriter& writer, const ir::Component& component);

// The statements that disarm every timer `effect` owns. Empty when it owns none. Each is safe to
// run when the timer never armed or already fired.
[[nodiscard]] std::vector<std::string> timer_disarm_lines(const ir::Component& component,
                                                          const ir::Effect& effect);

// The block that ends one run of an effect: `if (condition) { cleanup; disarms; mark cleaned }`.
// `cleanup` is the cleanup call statement, empty when the effect has none.
void emit_effect_teardown(CppWriter& writer, const std::string& condition, const std::string& state,
                          const std::string& cleanup, const std::vector<std::string>& disarms);

// Appends the C++ of one `startTimer` or `clearTimer` action to `body`. The start's callback runs
// the inline handler and then asks for an update, so an effect that depends on what the callback
// wrote re-runs. A bare harness that never attached a `TimerHost` runs no timer.
[[nodiscard]] bool emit_timer_action(const ir::Action& action, const ir::Component& component,
                                     std::span<const ir::Param> params,
                                     std::span<const ir::RecordType> records, std::string& body,
                                     std::string& error);

} // namespace tessera::compiler::codegen::internal
