// SPDX-License-Identifier: MIT

#pragma once

#include "events/emit_events.hpp"
#include "tessera/compiler/ir/component.hpp"

#include <span>
#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

struct CppWriter;

// One generated handler method: the sync body, the async starter pair, or the async effect
// coroutine, with the trailer the sync body ends with (emit_component.cpp). Split out at the
// file-size limit; the subject is the per-handler method, not the component around it.
bool emit_handler_method(CppWriter& writer, const ir::Component& component,
                         const ir::Handler& handler, const HandlerCaptureTable& handler_captures,
                         std::span<const ir::RecordType> records, bool has_update,
                         std::string& error);

// The statements of a synchronous handler: its actions over `params`, in one `StateBatch` when they
// need it, then the trailer. `run_effects` is false for a handler that runs inside
// `update_effects()`. Also the body of a timer closure (emit_timers.cpp).
bool emit_handler_statements(CppWriter& writer, const ir::Component& component,
                             const ir::Handler& handler, std::span<const ir::Param> params,
                             std::span<const ir::RecordType> records, bool has_update,
                             bool effect_owned, std::string& error);

} // namespace tessera::compiler::codegen::internal
