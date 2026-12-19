// SPDX-License-Identifier: MIT

// The "did an output move" check the generated behavior seam repeats in `refresh_behaviors` and
// `tick_behaviors`: hash the output accessors before and after the engine ran, and mark the
// component dirty with a scheduled update when the hash changed. Both are no-ops for a component
// with no outputs.

#pragma once

#include "core/codegen_internal.hpp"

#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

// `std::uint64_t <variable> = seed; <variable> = effect_hash(<variable>, read)...` over `reads`,
// the accessor calls (`this->beh_press_pressed()`).
void emit_output_hash(CppWriter& writer, const std::vector<std::string>& reads,
                      const std::string& variable);

// The `outputs_after` hash and the `if (outputs_after != outputs_before)` re-render.
void emit_output_change_check(CppWriter& writer, const std::vector<std::string>& reads);

} // namespace tessera::compiler::codegen::internal
