// SPDX-License-Identifier: MIT

// A static component tree as data (ADR-149, issue #1893). The Phase 0 spike: a generated
// `constexpr` row per node replaces the straight-line `make_unique<Node>` plus `set_*` calls that
// today dominate a generated base. Only the nodes known at generation time are rows; dynamic
// children, bindings and state-driven text stay in the generated code and address the created
// nodes through the pointer array `instantiate` fills.
//
// The table is layout, not behaviour: every row is constant, `instantiate` allocates exactly one
// Node per row (the same allocation the generated code made) and applies only constant attributes.
// No hidden allocation beyond the nodes themselves, and the hot path never reads the table again.

#pragma once

#include "tessera/foundation/value/class_list.hpp"
#include "tessera/foundation/value/symbol.hpp"
#include "tessera/ui/scene/aria_key.hpp"
#include "tessera/ui/scene/element_kind.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace tessera::ui {

class Node;

// One node of a generated component's static tree, in parent-before-child order.
struct ComponentTemplateNode {
    // 0 attaches the row to the component root; otherwise it is the 1-based row index of the
    // parent (row 1's parent can only be 0, and every row must come after its parent).
    std::uint16_t parent = 0;
    ElementKind element{};
    style::ClassList class_list{};
    // `element_name` spells a custom kind (`"View"` is a builtin, so a custom element needs its
    // name); empty means the builtin `element`.
    std::string_view element_name{};
    // Non-empty for a `Component` row: the child component's type name.
    style::Symbol component_name{};
    std::uint64_t node_id = 0;
    std::uint64_t automation_id = 0;
    AriaRole role = AriaRole::Generic;
    bool has_role = false;
    // Paint text of a `Text` row; empty leaves the paint data unset.
    std::string_view text{};
};

// Creates one node per row under `root` and applies each row's constant attributes. `ids` is the
// base added to every row's `node_id`, matching the generated base's per-instance offset. When
// `created` is not null it receives the node of each row, in table order, so generated code can
// keep the pointers it drives (dynamic children, state text, event bindings).
//
// `rows` must be in parent-before-child order and a row's parent must be an earlier row or the
// root; a violated row is skipped rather than attached to a wrong parent (the spike asserts the
// invariant in its tests, and the emitter only writes ordered tables).
void instantiate_component(std::span<const ComponentTemplateNode> rows, Node& root,
                           std::uint64_t ids, Node** created = nullptr);

} // namespace tessera::ui
