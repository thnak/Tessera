// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "emit_events.hpp"
#include "plan/emit_dynamic.hpp"

#include <optional>
#include <span>
#include <string>
#include <string_view>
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
// `records` is the module record table (issue #1239): a record item whose reads are all dotted
// leaves resolves to one capture per leaf.
[[nodiscard]] bool collect_handler_captures(const ir::Component& component, const DynamicPlan& plan,
                                            HandlerCaptureTable& table, std::string& error,
                                            std::span<const ir::RecordType> records = {});

// The capture records of one handler in one list template, in `Handler::captures` order. Shared by
// `collect_handler_captures` (the handler method's parameters) and the event collector (#1199,
// which stores the same records on the `EventAdapter`), so the two can never disagree. False with
// `error` set when the template does not declare a name the handler reads. Issue #1239: for a
// record item read only through dotted leaves (`n.id`), the record item expands to one capture per
// leaf at its position in the order; a whole-record read keeps the single whole capture.
[[nodiscard]] bool resolve_handler_captures(const ir::Handler& handler, const ListTemplate& list,
                                            std::vector<HandlerCapture>& out, std::string& error,
                                            std::span<const ir::RecordType> records = {});

// Issue #1239: the dotted reads of `loop_name` in the handler's actions, in first-read order (a
// whole-name read is returned as `loop_name` itself). Field-granular capture expands only when
// every read is a resolvable dotted leaf; a whole-name read, an optional-chain read, or a read of
// a record-typed member keeps the whole-record capture.
[[nodiscard]] std::vector<std::string> handler_dotted_reads(const ir::Handler& handler,
                                                            std::string_view loop_name);

// Issue #1239: the IR type of the dotted path `path` (`n.id`, `n.meta.id`) rooted at a loop item of
// type `item_type`, or empty when a step is not a declared record member. An `optional` member
// yields `optional<T>`.
[[nodiscard]] std::string handler_leaf_ir_type(std::span<const ir::RecordType> records,
                                               std::string_view item_type, std::string_view path);

// Issue #1239: the C++ parameter name for leaf path `n.meta.id` (`n_meta_id`).
[[nodiscard]] std::string handler_leaf_param_name(std::string_view path);

// payload_params of the handler with its captures first: `const std::string& item, int i, <payload
// parameters>`, the declaration of the handler method. Null when a payload has no C++ form.
[[nodiscard]] std::optional<PayloadParams>
handler_params(const ir::Handler& handler, const HandlerCaptureTable& table,
               std::span<const ir::RecordType> records = {});

// The handler's parameters followed by its captures as typed parameters, for emit_actions (a
// capture reads like a scalar callback payload).
[[nodiscard]] std::vector<ir::Param> handler_action_params(const ir::Handler& handler,
                                                           const HandlerCaptureTable& table);

} // namespace tessera::compiler::codegen::internal
