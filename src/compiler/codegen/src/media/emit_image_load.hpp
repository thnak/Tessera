// SPDX-License-Identifier: MIT

#pragma once

#include "events/emit_events.hpp"

#include <string>
#include <string_view>
#include <vector>

// Image load-outcome emission (#1358, ADR-098). The tracker member names, the header declarations
// and the flush-time dispatcher live apart from emit_events.cpp so both TUs stay under the file
// limit; the EventAdapter flags they read are in emit_events.hpp.
namespace tessera::compiler::codegen::internal {

// True when the component binds an image load outcome (`Image onLoad`/`onError`).
[[nodiscard]] bool component_has_image_loads(const std::vector<EventAdapter>& adapters);

// The generated member names of one node's image-load state: the tracker, the two pending flags
// and the recorded index. A component that binds only one side still declares both pending fields
// (unused ones are harmless).
[[nodiscard]] std::string image_load_tracker_member(unsigned ordinal);
[[nodiscard]] std::string image_load_pending_member(unsigned ordinal);
[[nodiscard]] std::string image_load_index_member(unsigned ordinal);
[[nodiscard]] std::string image_error_pending_member(unsigned ordinal);

// Declares one tracker member per adapted image node, its pending report and
// `dispatch_image_loads()`.
void emit_image_load_declarations(CppWriter& writer, const std::vector<EventAdapter>& adapters);

// Emits the `dispatch_image_loads()` definition: drains every pending report recorded by a tracker
// during paint and calls the node's onLoad/onError handler. flush_update() calls it at its top,
// outside the paint pass, so a handler may mutate the scene freely.
void emit_image_load_dispatch(CppWriter& writer, std::string_view component_name,
                              const std::vector<EventAdapter>& adapters);

} // namespace tessera::compiler::codegen::internal
