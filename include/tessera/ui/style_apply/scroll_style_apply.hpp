// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

namespace tessera::ui::style_apply {

// Copies the computed scroll runtime inputs onto a scene node (docs/specs/stylesheet-v1.md
// section 11): the scroll snap records, `scroll-behavior`, `overscroll-behavior`,
// `overscroll-effect` and the scrollbar look. These are runtime policy inputs for the scroll
// controller, never layout inputs, so the setters mark no dirty domain. `scrollbar-gutter` is
// deliberately absent: it is a layout input read by `src/ui/layout/layout_style.cpp`, not scene
// state. Returns true when any value changed.
[[nodiscard]] bool apply_scroll_style(Node& node, const style::ComputedStyle& style);

} // namespace tessera::ui::style_apply
