// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

namespace tessera::ui::style_apply {

// Records the node's resolved scroll snap role (container and/or area) and its `scroll-margin-*` /
// `scroll-padding-*` in the scroll controller's side table, or erases them when the style no longer
// declares any. Never marks a dirty domain: snap is a policy input read when a drag, fling, wheel
// or keyboard move comes to rest, and the insets are read by `scroll_into_view`. Returns true when
// a record changed, so a caller that memoises "already applied" can tell a change from no change.
bool apply_scroll_snap_style(Node& node, const style::ComputedStyle& style);

} // namespace tessera::ui::style_apply
