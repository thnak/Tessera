// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/style/cascade.hpp"

namespace tessera::ui::style {

// Records the node's resolved scroll snap role (container and/or area) in the scroll controller's
// side table, or erases it when the style no longer declares one. Never marks a dirty domain: snap
// is a policy input read when a drag or fling comes to rest. Returns true when a record changed, so
// a caller that memoises "already applied" can tell a snap change from no change.
bool apply_scroll_snap_style(Node& node, const ComputedStyle& style);

} // namespace tessera::ui::style
