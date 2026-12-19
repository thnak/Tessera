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

} // namespace tessera::compiler::codegen::internal
