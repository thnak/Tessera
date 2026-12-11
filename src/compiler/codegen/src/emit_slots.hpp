// SPDX-License-Identifier: MIT

#pragma once

#include "codegen_internal.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Named and indexed slots in generated C++ (ADR-131, docs/specs/ir-v1-slots.md). A component's
// slots are its `children` prop (the unnamed slot, `""`) and its `element` / `list<element>`
// props. Each is one `build()` parameter, a vector of the caller's nodes, in this order: `children`
// first, then the named slots in declaration order. A component with only `children` keeps the
// exact signature and members it had before named slots existed.
namespace tessera::compiler::codegen::internal {

struct SlotParam {
    std::string name;     // "" for `children`
    bool indexed = false; // a `list<element>` prop: one entry shown by index
};

// The slots of `component` in build-parameter order (empty when it takes none).
[[nodiscard]] std::vector<SlotParam> slot_params(const ir::Component& component);
// True when `component` takes any slot, so it has a `build(parent, ...slots)` overload.
[[nodiscard]] bool component_takes_slots(const ir::Component& component);
// The declared slot type of `name` ("" is `children`): `children`, `element` or `list<element>`;
// empty when the component declares no such slot.
[[nodiscard]] std::string_view slot_type(const ir::Component& component, std::string_view name);

// `slot` for `children`, `slot_<name>` for a named slot: the build() parameter, and the stem of
// the position members (`slot_parent_`, `slot_header_index_`, `set_slot_header_count()`).
[[nodiscard]] std::string slot_ident(std::string_view name);
// `std::vector<std::unique_ptr<tessera::ui::Node>> slot, ...` for the build() signature.
[[nodiscard]] std::string slot_parameter_list(const ir::Component& component);
// The caller's vector for slot `name` of the instance with `ordinal` (`slot_7`, `slot_7_header`).
[[nodiscard]] std::string caller_slot_vector(unsigned ordinal, std::string_view name);

// True when the component places slot `name` (a `Slot` node, or a direct forward of it).
[[nodiscard]] bool tree_places_slot(const ir::Node& root, std::string_view name);

// True when slot `name` of `component` must record where it sits and how many nodes it holds: a
// caller puts a conditional or list directly in it (#1171, #1179), its Slot has dynamic siblings
// (#1180), or a forwarder whose own slot needs it forwards straight into it (ADR-131).
[[nodiscard]] bool slot_needs_position(const ir::IrModule& module, const ir::Component& component,
                                       std::string_view name);

// A forward written directly as slot content (`<Menu>{children}</Menu>`): the component's slot
// `name` lands in slot `inner` of the static instance `ordinal`, after `before` static nodes and
// beside `others` static nodes in total.
struct DirectForward {
    unsigned ordinal = 0;
    std::string inner;
    std::size_t before = 0;
    std::size_t others = 0;
};
// `module` resolves multi-root siblings, which count their roots (ADR-132).
[[nodiscard]] std::optional<DirectForward> find_direct_forward(const ir::Component& component,
                                                               std::string_view name,
                                                               const ir::IrModule* module = nullptr);

// Header: the position members and accessors of every slot that needs them (delegating to the
// inner instance for a direct forward), and the entry storage of every indexed slot.
void emit_slot_members(CppWriter& writer, const ir::IrModule& module,
                       const ir::Component& component);

} // namespace tessera::compiler::codegen::internal
