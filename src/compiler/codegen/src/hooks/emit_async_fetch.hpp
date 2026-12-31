// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

#include <span>
#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

// The `Await` of method `fetch` (ADR-075): builds the request, awaits it on the run's context
// through the component's `FetchHost` and reads the body as the step's type. A bound result is
// appended to `scope`. `index` numbers the step's locals.
[[nodiscard]] bool emit_fetch_step(CppWriter& writer, const ir::Action& action, int index,
                                   const ir::Component& component,
                                   std::span<const ir::RecordType> records,
                                   std::vector<ir::Param>& scope, std::string& error);

// A `fetch` member of a `Promise` join: writes its request and returns in `call` the expression
// that starts it as a child task with the run context `context`.
[[nodiscard]] bool emit_fetch_child(CppWriter& writer, const ir::Action& action, int index,
                                    const std::string& context, const ir::Component& component,
                                    std::span<const ir::RecordType> records,
                                    std::span<const ir::Param> scope, std::string& call,
                                    std::string& error);

} // namespace tessera::compiler::codegen::internal
