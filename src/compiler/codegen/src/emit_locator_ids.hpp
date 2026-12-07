// SPDX-License-Identifier: MIT

// Typed locator constants (issue #1150, docs/design/app-testing-tsx.md section 3.1): for a
// component whose nodes carry an explicit `automationId`, the generated header gets a namespace
// `<Component>_ids` with one `inline constexpr std::uint64_t` per node, so an app test addresses
// `CounterCard_ids::add_button` instead of the magic number 1004 and a renamed node is a compile
// error.

#pragma once

#include "tessera/compiler/ir/component.hpp"

#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

// The namespace's lines (two-space indented to sit inside the module namespace), or empty when the
// component pins no automation id. The names derive from the node's static accessible name (the
// same rule as the automation manifest) plus its kind: `add_button`, `positive_text`; a node with
// no static name is `<kind>_<n>` (n counts per kind). A repeated name gets a `_2`, `_3` suffix, in
// document order.
[[nodiscard]] std::vector<std::string> emit_locator_ids(const ir::Component& component);

} // namespace tessera::compiler::codegen::internal
