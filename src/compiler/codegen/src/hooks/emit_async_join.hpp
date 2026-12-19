// SPDX-License-Identifier: MIT

// ADR-124 slice 6 (issue #1571): the C++ of a `join` action (`Promise.all` / `race` /
// `allSettled`) inside an async handler's coroutine. The children are the awaited service calls,
// created together with the run's context (a `race` gives them a scope token the winner cancels);
// the one `co_await` is a step boundary like any other. The runtime half is
// `tessera/appfw/async_join.hpp`.

#pragma once

#include "core/codegen_internal.hpp"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::codegen::internal {

// Writes into `out` the C++ call expression of the awaited service call `child`, created with the
// context expression `context`; false with `error` set on failure.
using JoinCallText =
    std::function<bool(const ir::Action& child, const std::string& context, std::string& out)>;

// The declaration of the local an awaited value is bound to. A service method's `int` is
// `std::int64_t` in C++ while an `int` state cell or local is `int`, so a scalar local is declared
// with its IR type's C++ spelling and converted once here; assigning a `const auto` int64 to an int
// cell was an implicit narrowing (MSVC C4244 under /WX). Other types keep `const auto`.
[[nodiscard]] std::string awaited_local(std::string_view ir_type, const std::string& name,
                                        const std::string& value);

// Emits the join as `index`-th of its handler and appends the locals it binds to `scope`
// (`settled<T>` for an `allSettled` member).
[[nodiscard]] bool emit_join_step(CppWriter& writer, const ir::Action& join, int index,
                                  const JoinCallText& call_text, std::vector<ir::Param>& scope,
                                  std::string& error);

} // namespace tessera::compiler::codegen::internal
