// SPDX-License-Identifier: MIT
//
// Cross-node drag helpers for static-text selection (issue #1326 slice 3c), split out of
// `static_selection.cpp` so the press/copy TU stays at its size budget. Both functions are
// plain-data in/out at the seam (the bridge state plus the scene root); the controller sync
// they perform is bridge-internal.
#pragma once

#include "static_selection_state.hpp"
#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/scene/static_selection.hpp"

#include <cstdint>

namespace tessera::ui {

// Keeps the controller's range on the installed extents first-entry segment
// ([extent_begin, size) - or the whole single-entry span when first==last), so revalidate,
// release and the single-node copy fallback keep reading a live range while the extent
// itself is carried in BridgeState + the router-visible range.
void sync_controller_to_extent(BridgeState& state, Node& root);

// The bridge's single-node publish rule, shared by press, drag and revalidate: a readable range in
// `node` sets selection_begin/end (the caret hidden at the range end) and, when `handles`, the two
// touch grab dots; anything else removes the decoration, which also routes a spanned node back to
// its span painter. Returns true when the payload changed.
bool publish_selection_decoration(Node& node, const text::SelectionRange& range, bool handles);

// The cross-node drag (issue #1326 slice 3c): hit resolution, the snapshot endpoint
// comparison, the fan-out gate and the extent install. Falls back to `drag_single_node`
// for same-entry endpoints and no-snapshot gestures, so slice-2 behaviour is preserved.
StaticSelectionRange drag_extent(BridgeState& state, Node& root, std::uint32_t pointer_id, float x,
                                 float y);

// The slice-2 single-node drag, unchanged: resolve the anchor node by id under `root`,
// refuse a gone or non-candidate anchor exactly as slice 2 did, extend through the
// controller. The cross-node drag reaches it only for same-entry endpoints and
// no-snapshot gestures, so single-node behaviour stays byte-identical.
StaticSelectionRange drag_single_node(BridgeState& state, Node& root, Node& hit, float x, float y);

} // namespace tessera::ui
