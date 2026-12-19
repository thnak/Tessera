// SPDX-License-Identifier: MIT

// The value options of a behavior (docs/specs/behavior-hooks-v1.md section 9): evaluating them into
// the `args_<member>` vector, and re-evaluating them when the component's state changed.
//
// A behavior's options are evaluated at attach; without a second evaluation a component whose
// option reads state or a prop (`useDocumentTitle({ title })`, `useClipboard({ text })`) kept the
// value it was attached with. `update_behavior_options()` runs at the top of every flush, evaluates
// the options again and hands them to `Instance::update`, which forwards to the engine only when
// the hash moved. It is emitted only for a component with at least one option that is not a
// literal, so every other generated base keeps its bytes.

#pragma once

#include "core/codegen_internal.hpp"
#include "emit_behavior_callbacks.hpp"

#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

// True when an own, attachable behavior has a value option that is not a literal.
[[nodiscard]] bool has_dynamic_behavior_options(const ir::Component& component);

// `args_<member>.clear();` then one `push_back` per option, in manifest order: a callback option is
// its handler id, a value option its evaluated expression. False after reporting through `error`.
[[nodiscard]] bool emit_behavior_arg_evaluation(CppWriter& writer, const ir::Component& component,
                                                const ir::Behavior& behavior,
                                                const std::vector<CallbackSlot>& callbacks,
                                                std::string& error);

// The `update_behavior_options()` definition, or nothing without a dynamic option.
[[nodiscard]] bool emit_update_behavior_options(CppWriter& writer, const ir::Component& component,
                                                std::string& error);

// The `void update_behavior_options();` declaration, or nothing without a dynamic option.
void emit_behavior_option_declaration(CppWriter& writer, const ir::Component& component);

// The call at the top of `flush_update()`, or nothing without a dynamic option.
void emit_behavior_option_update_call(CppWriter& writer, const ir::Component& component);

// The trailer of a handler body: re-evaluate the behavior options, run the effects they wake
// (a read on the rising edge lands before the effects, as in `flush_update`), then apply state.
// Effects run only when the component has any, so other bases keep their bytes.
//
// `run_effects` is false for an effect body or cleanup: `update_effects()` is already running
// those, so calling it again from their trailer recurses before the cleanup is marked clean
// (the router-shim Dual fixture segfaulted exactly there). `apply_state()` still runs because
// `update_effects()` itself ends with it; for a cleanup the only trailer left is the behavior
// options, which is also what `flush_update()` does before effects.
void emit_handler_trailer(CppWriter& writer, const ir::Component& component, bool run_effects);

} // namespace tessera::compiler::codegen::internal
