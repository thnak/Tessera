// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/properties/cascade.hpp"

#include <optional>
#include <string>

namespace tessera::ui::style {

// The token stream the engine-owned `--tessera-accent-color` custom property carries for this
// node, or nullopt when `accent-color` is `auto` (the widget keeps its own default, in Tessera the
// theme's `--accent`). A colour is carried as written so `resolve_variables` still finishes its
// `var()` and colour functions; `currentColor` becomes the element's own `color`, because a
// descendant part that reads the signal may set a different `color` and must see the declaring
// element's accent. `compute_style` publishes it (stylesheet-v1 section 11, Interaction row).
[[nodiscard]] std::optional<std::string> accent_signal(const ComputedStyle& style);

} // namespace tessera::ui::style
