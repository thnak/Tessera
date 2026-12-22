// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

#include <span>
#include <string>

// State writes of a generated handler: calls of the SDK's `tessera::ui::set_state`, which owns the
// render-time read, the dirty bits and the commit (docs/specs/state-updates-v1.md).
namespace tessera::compiler::codegen::internal {

// A `set` of a `state::` cell to `value` (C++ text), appended to `body`.
[[nodiscard]] bool emit_state_set(const ir::Action& action, const ir::Component& component,
                                  std::span<const ir::RecordType> records, const std::string& value,
                                  std::string& body, std::string& error);

// The parameter of a functional updater (`setN(v => v + 1)`), bound in `locals` to the cell's
// pending value for the emission of the action's value.
void bind_updater_param(const ir::Action& action, const ir::Component& component,
                        LocalBindings& locals);

// One unrecorded write: `set_state(state_n_, <value>, dirty_, kBit_state_n_);`.
[[nodiscard]] std::string state_set_line(const std::string& id, const std::string& value);

// True when the statements of `actions` must share one `StateBatch`. A handler with a single
// statement has nothing to read after its write, so it opens none.
[[nodiscard]] bool needs_state_batch(std::span<const ir::Action> actions);

// `tessera::ui::after_commit` for the component member function `method`.
[[nodiscard]] std::string after_commit_line(const std::string& method);

} // namespace tessera::compiler::codegen::internal
