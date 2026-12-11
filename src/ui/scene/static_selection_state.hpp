// SPDX-License-Identifier: MIT
//
// The bridge's shared state (issue #1326 slices 2-3b), named by the two bridge TUs:
// `static_selection.cpp` (press/drag/copy/revalidate) and `static_selection_select_all.cpp`
// (Ctrl+A scope extents). The state outlives the bridge - the installing host owns it and clears
// the bridge from the router before destroying it - so it is a plain struct, never a singleton.
#pragma once

#include "static_selection_scope.hpp"
#include "tessera/hal/clipboard.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/paint/paint_text_metrics.hpp"
#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/text/selection_controller.hpp"

#include <cstdint>

namespace tessera::ui {

struct BridgeState {
    // Borrowed from the installing host; valid until it clears the bridge. This is a pointer to
    // the host's provider slot, not to the provider object: AppHost replaces its
    // SceneStyleProvider on every style-tree rebuild (host_style_tree.cpp), so a captured raw
    // pointer dangles after the first rebuild -- the slot is stable for the host's lifetime and
    // is re-read on every resolve. Null slot (or null inside it) resolves against an empty
    // computed style, and null metrics against the deterministic stub, which is what a headless
    // host without a font stack wants.
    paint::StyleProvider* const* styles_slot = nullptr;
    const paint::PaintTextMetricsSource* metrics = nullptr;
    // The copy sink. Null (or an Unsupported backend) makes copy a no-op that leaves the chord
    // to the app: the range stays selected, nothing is written.
    hal::Clipboard* clipboard = nullptr;
    text::SelectionController controller;
    // The pointer whose press owns the gesture in flight, 0 when none. The router guarantees it
    // asks for Drag only from that pointer; the bridge re-checks so a stale sequence cannot
    // extend a gesture it did not start.
    std::uint32_t gesture_pointer = 0;
    // The node whose PaintData decoration this bridge published last, resolved by id on every
    // use - never dereferenced raw across calls, so a destroyed node cannot dangle here.
    NodeId decorated_id = 0;
    // The scope snapshot from the last press that started a static selection (issue #1326 slice
    // 3a), replaced by the Ctrl+A capture (slice 3b): plain data for the cross-node slices.
    // Cleared on a press that names no candidate, so a stale snapshot never outlives the gesture
    // that took it; capacity is retained across captures (clear() keeps it).
    ScopeSnapshot scope;
    // The installed scope-extent selection (slice 3b): true while the controller's range is the
    // anchor segment of a multi-node extent rather than a single-node selection. Set only by
    // SelectAll and cleared by every press/drag path that re-enters the single-node flow and by
    // revalidate when the extent dies, so the two forms never mix. The extent indices themselves
    // live on the router-visible `StaticSelectionRange`; this bit is how copy and revalidate know
    // to read them.
    bool extent_installed = false;
};

// The host's current provider through the slot (BridgeState::styles_slot): re-read on every call
// because rebuilds replace the object. Null when no host lent one. Shared by the two bridge TUs.
[[nodiscard]] paint::StyleProvider* styles_of(const BridgeState& state);

} // namespace tessera::ui
