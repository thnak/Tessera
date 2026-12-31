// SPDX-License-Identifier: MIT

// A presentation attribute the compiler could not write into the node's own payload (a `var()`
// `fill` or `stroke` of a `Path`, its `strokeDasharray`): an inline declaration named
// `-attr-<property>` that ranks below every declaration of the node.
#pragma once

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

#include <string_view>

namespace tessera::ui::style {

[[nodiscard]] bool is_attribute_declaration(std::string_view name) noexcept;

// Declares the node's attribute values in `result` where the node's own rules declared nothing.
// Call it before the inline declarations (which overwrite it) and before `var()` substitution.
void apply_attribute_declarations(const Node& node, ComputedStyle& result,
                                  const ComputedStyle* parent);

} // namespace tessera::ui::style
