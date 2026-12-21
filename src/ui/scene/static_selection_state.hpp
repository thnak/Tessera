// SPDX-License-Identifier: MIT
//
// The bridge's shared state (issue #1326 slices 2-3c), named by the bridge TUs:
// `static_selection.cpp` (press/drag/copy/revalidate), `static_selection_select_all.cpp`
// (Ctrl+A scope extents), `static_selection_extent.cpp` (extent publish/copy-join/drag
// resolution, slice 3c) and `static_selection_scope.cpp` (the collector). The state outlives
// the bridge - the installing host owns it and clears the bridge from the router before
// destroying it - so it is a plain struct, never a singleton.
#pragma once

#include "static_selection_scope.hpp"
#include "tessera/hal/clipboard.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/paint/paint_text_metrics.hpp"
#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/text/selection_controller.hpp"

#include <cstdint>
#include <vector>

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
    // The same slot shape for the lent paint metrics source (slice T4): the host's slot is
    // stable for its lifetime and re-read on every hit (`metrics_of`), so the window driver can
    // clear it before the text stack dies and re-lend the replacement after a device-loss
    // recreation without rebuilding the bridge. Null slot (or null inside it) is the stub.
    const paint::PaintTextMetricsSource* const* metrics_slot = nullptr;
    // The copy sink. Null (or an Unsupported backend) makes copy a no-op that leaves the chord
    // to the app: the range stays selected, nothing is written.
    hal::Clipboard* clipboard = nullptr;
    text::SelectionController controller;
    // The pointer whose press owns the gesture in flight, valid while `gesture_live` (the mouse is
    // pointer 0 on every platform, so the id alone cannot say "none"). The router guarantees it
    // asks for Drag only from that pointer; the bridge re-checks so a stale sequence cannot
    // extend a gesture it did not start.
    std::uint32_t gesture_pointer = 0;
    bool gesture_live = false;
    // The last pointer point of the gesture (issue #1326 tail): drag-select autoscroll steps the
    // scroll ancestor while the pointer is held still at an edge, so the bridge must remember
    // where the pointer is without a new event. Updated by Press and Drag; meaningless when
    // `drag_active` is false.
    float drag_x = 0.0f;
    float drag_y = 0.0f;
    bool drag_active = false;
    // True when the gesture that made the settled selection was a touch: only then do its
    // endpoints paint grab dots. A mouse or pen selection, Ctrl+A and an accessibility request
    // show none, as native desktop selection does.
    bool touch_handles = false;
    // Which touch selection handle the in-flight pointer grabbed (issue #1326 tail), if any:
    // Start/End move that endpoint alone while the other stays at the press anchor. None is an
    // ordinary text drag (or no gesture).
    enum class Handle : std::uint8_t {
        None,
        Start,
        End,
    };
    Handle handle_drag = Handle::None;
    // The nearest scroll ancestor of the last drag point, resolved by id on every autoscroll
    // step (a removed subtree resolves to null and stops the scroll). Kept so a pointer dragged
    // past the scroller's outer box keeps scrolling the container it started in; one scroller at
    // a time, never a chain.
    NodeId autoscroll_id = 0;
    // The node whose PaintData decoration this bridge published last, resolved by id on every
    // use - never dereferenced raw across calls, so a destroyed node cannot dangle here.
    NodeId decorated_id = 0;
    // The scope snapshot from the last press that started a static selection (issue #1326 slice
    // 3a), replaced by the Ctrl+A capture (slice 3b): plain data for the cross-node slices.
    // Cleared on a press that names no candidate, so a stale snapshot never outlives the gesture
    // that took it; capacity is retained across captures (clear() keeps it).
    ScopeSnapshot scope;
    // The installed scope-extent selection (slices 3b-3c): true while the controller's range is
    // the anchor segment of a multi-node extent rather than a single-node selection. Set only by
    // SelectAll and by a cross-node drag (slice 3c), and cleared by every press that re-enters
    // the single-node flow and by revalidate when the extent dies, so the two forms never mix.
    // The extent indices themselves live on the router-visible `StaticSelectionRange`; this bit
    // is how copy and revalidate know to read them.
    bool extent_installed = false;
    // The construction serial the installed single-node selection was captured against (issue
    // #1326 tail T3b). The controller's range names only a node id, so this is what lets the
    // accessibility description tell "the node I selected" from "a rebuilt node wearing its id".
    // Zero for an extent (each ScopeEntry carries its own serial) and after a clear.
    std::uint32_t selection_serial = 0;
    // Increments whenever the settled selection changes (press, drag, Ctrl+A, an AT-SPI
    // caret/range request, or a revalidate clear). The window driver compares it to the last
    // value it published to accessibility, so a selection change rebuilds the semantics snapshot
    // once - never per frame.
    std::uint64_t selection_epoch = 0;
    // ---- Slice 3c extent gesture state -----------------------------------------------
    // The snapshot entry index the press landed in (the drag anchor), plus its byte offset:
    // a cross-node drag resolves the pointer's endpoint against the press-time snapshot, and
    // the anchor never moves for the gesture's duration (even when a drag re-enters the anchor
    // node's own bytes, normalization reads the anchor from here, not from the controller).
    std::uint32_t press_entry = 0;
    std::size_t press_offset = 0;
    bool have_press_entry = false;
    // The extent currently installed and painted, as {first, first_begin, last, last_end}
    // snapshot indices/offsets, plus the last extent this bridge published decorations for.
    // `published_*` is the drag gate: fan-out republishes only when the tuple changes, so a
    // pointer move inside the same covered set costs nothing (one snapshot binary search for
    // the hit entry, no scene walk). `have_published` distinguishes "never published" from a
    // published tuple that happens to read {0,0,0,0}.
    std::uint32_t extent_first = 0;
    std::size_t extent_begin = 0;
    std::uint32_t extent_last = 0;
    std::size_t extent_end = 0;
    std::uint32_t published_first = 0;
    std::size_t published_begin = 0;
    std::uint32_t published_last = 0;
    std::size_t published_end = 0;
    bool have_published = false;
    // Every node id this bridge has decorated for the current extent, in snapshot order
    // (first entry first). Fan-out clear resolves each by id under the current root; a node
    // that left the scene is a no-op. Capacity retained across publishes.
    std::vector<NodeId> decorated_ids;
    // Test-only seam: counted by the fan-out gate each time it republishes a changed extent,
    // so a test can pin "unchanged endpoints do not republish" without a publish hook.
    std::uint64_t publish_count = 0;
};

// The host's current provider through the slot (BridgeState::styles_slot): re-read on every call
// because rebuilds replace the object. Null when no host lent one. Shared by the bridge TUs.
[[nodiscard]] paint::StyleProvider* styles_of(const BridgeState& state);

// The sheet's `@font-feature-values` table through the same provider (issue #1011): null when no
// provider is lent, so geometry matches paint's named `font-variant-alternates` resolution.
[[nodiscard]] inline const style::FontFeatureValuesTable*
font_feature_values_of(const BridgeState& state) {
    const paint::StyleProvider* const styles = styles_of(state);
    return styles != nullptr ? styles->font_feature_values() : nullptr;
}

// The lent paint metrics source through its slot (BridgeState::metrics_slot), re-read on every
// hit: the window driver replaces the text stack across device generations, so the value the
// slot held at bridge build time is not the value a later press may read. Null when no host lent
// one (the deterministic stub, byte-identical to a headless host). Shared by the bridge TUs.
[[nodiscard]] const paint::PaintTextMetricsSource* metrics_of(const BridgeState& state);

} // namespace tessera::ui
