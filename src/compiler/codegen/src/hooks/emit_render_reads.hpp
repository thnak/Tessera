// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

#include <span>
#include <string>
#include <string_view>
#include <vector>

// A closure that outlives its handler keeps the values of the render that made it, as in React
// (docs/specs/state-updates-v1.md section 4): an async handler after its first `await`, a timer
// callback, a view-transition update. The generated code copies the state cells and value props
// the closure reads into `tessera_render_*` locals; the reads inside it name the copies.
namespace tessera::compiler::codegen::internal {

// The state cells and props `actions` read, each once, as action parameters named by their IR id
// (`state::n`): `payload_field_locals` binds such a parameter to its copy.
[[nodiscard]] std::vector<ir::Param> render_reads(std::span<const ir::Action> actions,
                                                  const ir::Component& component);

[[nodiscard]] bool is_render_read(const ir::Param& param);

// `tessera_render_state_n_` for `state::n`.
[[nodiscard]] std::string render_copy_name(std::string_view id);

// One `const auto` line per copy, for a closure that captures its scope.
[[nodiscard]] std::string render_copy_lines(std::span<const ir::Param> reads);

// The copies as trailing by-value parameters of a coroutine (`, int tessera_render_state_n_`) and
// the arguments that fill them (`, state_n_`): the host resumes a run after the handler returned,
// so the frame takes its copies at the call.
[[nodiscard]] std::string render_copy_params(std::span<const ir::Param> reads,
                                             std::span<const ir::RecordType> records);
[[nodiscard]] std::string render_copy_args(std::span<const ir::Param> reads);

} // namespace tessera::compiler::codegen::internal
