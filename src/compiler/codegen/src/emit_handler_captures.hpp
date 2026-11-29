// SPDX-License-Identifier: MIT

#pragma once

#include "codegen_internal.hpp"
#include "emit_dynamic.hpp"

#include <map>
#include <string>
#include <vector>

// Issue #1196: a handler written inside a `.map` list template may read the template's item and
// index. The IR records the names it reads (`Handler::captures`); the loop supplies their types.
// The generated method takes them as leading parameters, and the per-item callback lambda that
// binds it passes the item's current values (emit_item_props.cpp).
namespace tessera::compiler::codegen::internal {

// One captured loop name with its IR and C++ types.
struct HandlerCapture {
    std::string name;
    std::string ir_type;  // `int` for the index, the source list's element type for the item
    std::string cpp_type; // the by-value C++ type (`int`) or the element type (`std::string`)
    bool is_index = false;
};

// Handler id -> its captures, in `Handler::captures` order. A handler with none has no entry.
using HandlerCaptureTable = std::map<std::string, std::vector<HandlerCapture>>;

// Resolves the captures of every handler a node of a list template binds, against that template's
// loop. A capture the template does not declare is an error (the validator reports it first).
[[nodiscard]] bool collect_handler_captures(const ir::Component& component, const DynamicPlan& plan,
                                            HandlerCaptureTable& table, std::string& error);

// payload_params of the handler with its captures first: `const std::string& item, int i, <payload
// parameters>`, the declaration of the handler method. Null when a payload has no C++ form.
[[nodiscard]] std::optional<PayloadParams> handler_params(const ir::Handler& handler,
                                                          const HandlerCaptureTable& table);

// The handler's parameters followed by its captures as typed parameters, for emit_actions (a
// capture reads like a scalar callback payload).
[[nodiscard]] std::vector<ir::Param> handler_action_params(const ir::Handler& handler,
                                                           const HandlerCaptureTable& table);

} // namespace tessera::compiler::codegen::internal
