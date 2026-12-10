// SPDX-License-Identifier: MIT

// ADR-124 slice 6 (issue #1571): the C++ of a `join` action (`Promise.all` / `race` /
// `allSettled`) inside an async handler's coroutine. The children are the awaited service calls,
// created together with the run's context (a `race` gives them a scope token the winner cancels);
// the one `co_await` is a step boundary like any other. The runtime half is
// `tessera/appfw/async_join.hpp`.

#pragma once

#include "codegen_internal.hpp"

#include <functional>
#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

// Writes into `out` the C++ call expression of the awaited service call `child`, created with the
// context expression `context`; false with `error` set on failure.
using JoinCallText =
    std::function<bool(const ir::Action& child, const std::string& context, std::string& out)>;

// Emits the join as `index`-th of its handler and appends the locals it binds to `scope`
// (`settled<T>` for an `allSettled` member).
[[nodiscard]] bool emit_join_step(CppWriter& writer, const ir::Action& join, int index,
                                  const JoinCallText& call_text, std::vector<ir::Param>& scope,
                                  std::string& error);

} // namespace tessera::compiler::codegen::internal
