// SPDX-License-Identifier: MIT

#pragma once

#include "codegen_internal.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
namespace tessera::compiler::codegen::internal {

// The declared record `name` of `module`, or null. A record name in an IR type is what selects the
// aggregate form of a prop default or a `useState` initial.
[[nodiscard]] const ir::RecordType* find_record_type(const ir::IrModule& module,
                                                     std::string_view name);

// The module's component record for an IR component id, or nullptr when the id is unknown.
[[nodiscard]] const ir::Component* find_module_component(const ir::IrModule& module,
                                                         std::string_view id);

// Finds `id` among the module's components, or null.
[[nodiscard]] const ir::Component* find_component(const ir::IrModule& module, std::string_view id);

// True when `expr` reads a prop of its component (a `prop::` ref anywhere in the tree). A state
// whose initial reads a prop cannot take it in a member initializer: the owner writes the prop in
// its apply_props() after the callee is constructed (issue #1055).
[[nodiscard]] bool reads_prop(const ir::Expr& expr);

// The seeded-once flag of a state whose initial reads a prop.
[[nodiscard]] std::string state_seeded_name(std::string_view state_id);

// The string literal of `expr`, or nullopt when it is not a string literal.
[[nodiscard]] std::optional<std::string_view> literal_string(const ir::Expr* expr);

// The decimal `automation_id` of a node, or nullopt when it is empty or not a plain integer.
[[nodiscard]] std::optional<std::uint64_t> parse_automation_id(std::string_view text);

// The generated struct member that owns a referenced component instance.
[[nodiscard]] std::string instance_member(unsigned ordinal);

// True when a generated member name is already used by the base's own API (`build`, `mount`, ...),
// so an accessor of that name would collide.
[[nodiscard]] bool reserved_member(std::string_view name);

// `slot` for `children`, `slot_<name>` for a named slot: the build() parameter, and the stem of
// the position members (`slot_parent_`, `slot_header_index_`, `set_slot_header_count()`).
[[nodiscard]] std::string slot_ident(std::string_view name);

// `length(prop::panels)` of an indexed slot (ADR-131, issue #1610): the entry count member the
// generated build() records, or empty when `expr` is not a `list<element>` prop ref.
[[nodiscard]] std::string slot_entries_count(const ir::Expr& expr, const ir::Component& component);

// True when the component, or any component instance it owns (transitively), has a node with
// `onSizeChange`. Only such components get the observation members and methods, so every other
// generated file stays byte-identical.
[[nodiscard]] bool observes_size(const ir::Component& component, const ir::IrModule& module);

// The same walk from a given composition depth; `depth` past 32 stops it, which keeps a component
// cycle from recursing (the cycle itself is rejected before emission).
[[nodiscard]] bool component_observes(const ir::Component& component, const ir::IrModule& module,
                                      int depth);

// The binding for an IR reference id inside a list template, or nullptr outside one.
[[nodiscard]] const LocalBinding* find_local(const LocalBindings& locals, std::string_view id);

// The shared unsupported-diagnostic sink of the composition emitters.
[[nodiscard]] bool fail_unsupported(std::string& error, std::string message);

// The decoded types of every `fetch` step (ADR-075) in `component`'s handlers, appended to `out`.
void collect_fetch_types(const ir::Component& component, std::vector<std::string>& out);

// Whether a list loop under `node` repeats over a constant table of records, so the component names
// their struct.
[[nodiscard]] bool loops_over_record_rows(const ir::Node& node, const ir::IrModule& module);

// The single type inside any `list<>`/`optional<>` wrappers (`optional<Size>` -> `Size`).
[[nodiscard]] std::string_view innermost_record_name(std::string_view ir_type);

} // namespace tessera::compiler::codegen::internal
