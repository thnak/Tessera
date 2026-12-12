// SPDX-License-Identifier: MIT
//
// Touch selection handles for static text (issue #1326 tail, G-02): geometry for the two grab
// dots a settled range paints, hit testing a touch press against them, and the press-time state
// that makes a handle drag move only its endpoint. Plain data at the seam; the controller and the
// extent snapshot are reached only through BridgeState, exactly as the other bridge TUs do.
#pragma once

#include "static_selection_state.hpp"
#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/scene/static_selection.hpp"

#include <cstdint>

namespace tessera::ui {

// A resolved selection endpoint: the live node, its byte offset, and (for an installed extent)
// the snapshot entry index. `valid` is false when the selection has no readable endpoint.
struct SelectionHandleAnchor {
    bool valid = false;
    NodeId node = 0;
    std::size_t offset = 0;
    std::uint32_t entry = 0;
    bool extent = false;
};

// Resolves the start or end endpoint of the settled selection against the live scene. The start
// is the first covered node's `extent_begin` (or the single range's start), the end is the last
// covered node's `extent_end` (or the range's end).
[[nodiscard]] SelectionHandleAnchor selection_handle_anchor(const BridgeState& state, Node& root,
                                                            bool start);

// True when a touch press at (x, y) lands inside either 44 dp handle target of the settled
// selection. When true, `out` names the grabbed handle.
[[nodiscard]] bool hit_selection_handle(const BridgeState& state, Node& root, float x, float y,
                                        BridgeState::Handle& out);

// Installs the handle-drag gesture for a press that hit a handle: the grabbed endpoint moves,
// the other stays the anchor. Returns the range as it stands (unchanged at press time).
[[nodiscard]] StaticSelectionRange begin_handle_drag(BridgeState& state, Node& root,
                                                     std::uint32_t pointer_id,
                                                     BridgeState::Handle handle);

// Extends the grabbed endpoint of an installed extent to the pointer (issue #1326 tail). The
// grab dots hang below the line, so the pointer is often outside the text box a normal drag hit
// test needs; the endpoint's own node is resolved from the snapshot instead and its painted hit
// clamps the point, moving one end of the extent while its entry span stays put.
[[nodiscard]] StaticSelectionRange drag_handle_extent(BridgeState& state, Node& root, float x,
                                                      float y);

} // namespace tessera::ui
