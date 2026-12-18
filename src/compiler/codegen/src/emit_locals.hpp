// SPDX-License-Identifier: MIT

// The names an expression or handler body can read: loop locals, scalar callback payloads, the
// readable fields of event payload records, and the capture separator between a handler's own
// parameters and list-template captures. Split from `codegen_internal.hpp` to stay under the
// file-size limit (#1235).

#pragma once

#include "tessera/compiler/ir/action.hpp"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::codegen::internal {

// One loop local (`item`, `index`) visible inside a generated list-item builder: the IR reference
// id the template expressions use, the C++ expression that names the value, and its IR element
// type. Generated item bodies bind the item by `const T&` and the index as `std::size_t`; the C++
// form is what expression emission substitutes for the IR reference.
struct LocalBinding {
    std::string name;
    std::string cpp;
    std::string ir_type;
    // Non-empty for a payload field that has no expression form: the diagnostic to report
    // instead of emitting C++.
    std::string error = {};
    // True for the bare payload-record parameter (`e` of a `TextChangeEvent` handler), so a
    // dotted read of a field that is not exposed and a bare record use report a named payload
    // diagnostic rather than the generic unresolved-reference message.
    bool payload_base = false;
};
using LocalBindings = std::vector<LocalBinding>;

// The handler parameters a handler body can read by name: scalar callback payloads (`v`) and the
// readable fields of every event payload record (`e.x`, `e.value`, `e.anchor`, ...).
[[nodiscard]] std::vector<LocalBinding> payload_field_locals(std::span<const ir::Param> params);

// Internal separator `handler_action_params` inserts between the handler's own parameters and the
// list-template captures it appends, so `payload_field_locals` can tell a scalar callback parameter
// whose name contains an underscore (`next_value`) from a field-granular capture leaf (`n_id`).
inline constexpr std::string_view kActionCaptureBoundary = "tessera.capture";

// Appends the readable fields of one payload record parameter (`append_payload_record_locals`
// lives in emit_payload_fields.cpp, split out to keep this table under the file-size target).
void append_payload_record_locals(std::string_view record, std::string_view name,
                                  LocalBindings& locals);

// The binding for an IR reference id inside a list template, or nullptr outside one.
[[nodiscard]] const LocalBinding* find_local(const LocalBindings& locals, std::string_view id);

} // namespace tessera::compiler::codegen::internal
