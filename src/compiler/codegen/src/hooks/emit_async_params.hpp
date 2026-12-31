// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "events/emit_handler_captures.hpp"

#include <optional>
#include <span>
#include <string>
#include <vector>

// ADR-124: the parameters of an async handler. The event's payload and the loop values are only
// valid while the handler is called, and the run resumes later, so the coroutine takes its own copy
// of each: by value, and the text a payload record borrows as `std::string`s the record is pointed
// back at.
namespace tessera::compiler::codegen::internal {

struct AsyncRunParams {
    std::string decl;                  // `, int a, std::string tessera_own_e_value`
    std::string args;                  // the matching arguments at the starter: `, a, ...`
    std::vector<std::string> prologue; // the statements the coroutine starts with
};

// The run parameters of `handler`: its list captures, then its own parameters. Null when a payload
// has no C++ form.
[[nodiscard]] std::optional<AsyncRunParams>
async_run_params(const ir::Handler& handler, const HandlerCaptureTable& captures,
                 std::span<const ir::RecordType> records);

} // namespace tessera::compiler::codegen::internal
