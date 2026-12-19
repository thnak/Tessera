// SPDX-License-Identifier: MIT

// The callback options of a behavior (issue #1145): the 1-based handler id table and the statement
// that runs the handler a fired accelerator maps to. Split from emit_behaviors.cpp, which owns the
// rest of the behavior surface.

#pragma once

#include "core/codegen_internal.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

// `useTransition` and `useDeferredValue` are registered engine behaviors, but the generated base
// reads the component's own pending model for them (a `TransitionMark`, a `DeferredScalar`) because
// the marked setter and the resource subscription already drive that state; there is no scene
// target to attach to and nothing for an `Instance` slot to own.
[[nodiscard]] bool model_backed_behavior(const ir::Behavior& behavior);

// A callback option's handler id. Ids are 1-based ordinals over the component's callback args in
// declaration order (0 is "no handler"), so the id table is a pure function of the IR and the
// generated base needs no registry.
struct CallbackSlot {
    const ir::Behavior* behavior = nullptr;
    const ir::BehaviorArg* arg = nullptr;
    std::uint32_t id = 0;
};

[[nodiscard]] std::vector<CallbackSlot> callback_slots(const ir::Component& component);

[[nodiscard]] std::uint32_t callback_id(const std::vector<CallbackSlot>& slots,
                                        const ir::BehaviorArg& arg);

// The C++ statements that run the handler a callback arg names, or nullopt with `error` set. A
// payload-free handler is called with an empty `Event`; a handler with one scalar or string
// parameter reads the first value of the behavior's `CallbackPayload` (a local named `payload` in
// the dispatch) after a kind check.
[[nodiscard]] std::optional<std::vector<std::string>>
callback_call(const ir::Component& component, const std::vector<const ir::Binding*>& bindings,
              const CallbackSlot& slot, std::string& error);

} // namespace tessera::compiler::codegen::internal
