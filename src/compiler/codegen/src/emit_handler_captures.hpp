// SPDX-License-Identifier: MIT

#pragma once

#include "codegen_internal.hpp"
#include "emit_dynamic.hpp"
#include "emit_events.hpp"

#include <optional>
#include <string>
#include <vector>

// Issue #1196: a handler written inside a `.map` list template may read the template's item and
// index. The IR records the names it reads (`Handler::captures`); the loop supplies their types.
// The generated method takes them as leading parameters, and the per-item callback lambda that
// binds it passes the item's current values (emit_item_props.cpp).
//
// The `HandlerCapture`/`HandlerCaptureTable` types live in emit_events.hpp, because an
// `EventAdapter` of a scene event that binds such a handler carries the same records (#1199).
namespace tessera::compiler::codegen::internal {

// Resolves the captures of every handler a node of a list template binds, against that template's
// loop. A capture the template does not declare is an error (the validator reports it first).
[[nodiscard]] bool collect_handler_captures(const ir::Component& component, const DynamicPlan& plan,
                                            HandlerCaptureTable& table, std::string& error);

// The capture records of one handler in one list template, in `Handler::captures` order. Shared by
// `collect_handler_captures` (the handler method's parameters) and the event collector (#1199,
// which stores the same records on the `EventAdapter`), so the two can never disagree. False with
// `error` set when the template does not declare a name the handler reads.
[[nodiscard]] bool resolve_handler_captures(const ir::Handler& handler, const ListTemplate& list,
                                            std::vector<HandlerCapture>& out, std::string& error);

// payload_params of the handler with its captures first: `const std::string& item, int i, <payload
// parameters>`, the declaration of the handler method. Null when a payload has no C++ form.
[[nodiscard]] std::optional<PayloadParams> handler_params(const ir::Handler& handler,
                                                          const HandlerCaptureTable& table);

// The handler's parameters followed by its captures as typed parameters, for emit_actions (a
// capture reads like a scalar callback payload).
[[nodiscard]] std::vector<ir::Param> handler_action_params(const ir::Handler& handler,
                                                           const HandlerCaptureTable& table);

} // namespace tessera::compiler::codegen::internal
