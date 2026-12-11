// SPDX-License-Identifier: MIT
//
// The router-side seam for static-text selection (issue #1326 slice 2): the `InputRouter` owns
// the decision - when a press starts, extends or ends a selection, and when the copy chord
// copies it - but the geometry that turns a world point into a byte offset
// (`paint::text_node_hit`, which resolves the content box exactly as paint does) and the text
// layer that owns the range (`text::SelectionController`) live downstream of `tessera_scene`,
// where the router sits: `tessera_scene` links only `tessera_rhi` and `tessera_input`, while
// `tessera_text_edit` (the controller, and the hal clipboard) and `tessera_paint` (the geometry)
// both sit above it. Naming either type here would invert that graph, so the seam is plain data
// only: node ids, half-open byte offsets, and borrowed function pointers. The implementation
// (`src/ui/scene/static_selection.cpp`, compiled into `tessera_app` - the one library that links
// paint, text-edit and the app's styles/metrics together) owns the controller, the decoration
// publishing and the clipboard write behind `copy`.
//
// The router stores this struct by value and treats it as app state, exactly like the
// accelerators and the borrowed host services: it survives `InputRouter::reset()`, and the host
// that installed it clears it (with `user` pointing at host state) when that state dies. A
// router with no bridge installed selects nothing, which keeps every existing headless user of
// the router byte-identical. No hook may dereference a node the router handed it as a raw
// pointer across calls: the router resolves every node by id under the scene root of the event
// being dispatched, so a node removed mid-gesture fails soft (the selection ends) instead of
// dangling.
#pragma once

#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/scene/node_types.hpp"

#include <cstddef>
#include <cstdint>

namespace tessera::ui {

// What the router asks the bridge to do with one input event. The router decides *when* (it owns
// the press, the capture and the click streak); the bridge decides *what* (the hit, the range,
// the paint). `clicks` is meaningful only for `Press`.
enum class StaticSelectionAction : std::uint8_t {
    // A primary press landed on a candidate node: (re)start the selection there. The router
    // passes the streak the synthesizer peeks at press time, so a double-click selects its word
    // on the second PointerDown, before the release.
    Press,
    // The pressed pointer moved: extend the gesture to this point. The bridge ignores the move
    // unless it belongs to the gesture it started.
    Drag,
    // The pressed pointer went up or was cancelled: end the gesture and keep the range. A
    // selection persists after release until the next press or until it becomes unreadable.
    Release,
    // The copy chord landed (or the router found the settled range unreadable): copy the
    // current readable range, if any. An empty range writes nothing.
    Copy,
};

// One selection the router can see, in plain data: the node it lives in and its half-open byte
// range. `node == 0` is "no selection". Deliberately not `text::SelectionRange`: the scene layer
// may not name the text layer's types (see the file header).
struct StaticSelectionRange {
    NodeId node = 0;
    std::size_t begin = 0;
    std::size_t end = 0;
    // True when the range names one node's text and covers at least one byte: the only shape a
    // copy may read, mirroring `SelectionRange::is_readable`.
    [[nodiscard]] bool readable() const noexcept {
        return node != 0 && end > begin;
    }
};

struct StaticSelectionBridge {
    // Borrowed context owned by the installing host; valid until it clears the bridge.
    void* user = nullptr;
    // True when `node` may host a static selection at all: a `Text` node with painted text, no
    // inline spans, whose inherited `user-select` is not `none`. The router calls this on the
    // press target only; the bridge re-checks the policy on every publish (see `apply`).
    bool (*candidate)(void* user, const Node& node) = nullptr;
    // Runs one action for the pointer at world point (x, y) and returns the selection as it
    // stands afterwards (`node == 0` when there is none). `Press` also publishes the decoration;
    // `Drag` publishes only when the range changed; `Release` publishes nothing (the range
    // stays); `Copy` writes the readable range through the host clipboard and touches nothing
    // when the range is empty or unreadable. A null pointer disables the hook.
    StaticSelectionRange (*apply)(void* user, Node& root, StaticSelectionAction action,
                                  std::uint32_t pointer_id, float x, float y,
                                  std::uint32_t clicks) = nullptr;
    // Re-reads the settled selection against the scene: resolves its node by id, drops it when
    // the node left the scene, went hidden or unselectable, or its text shrank past the range,
    // clears the published decoration in those cases, and returns what remains. Called whenever
    // the router is about to read the range (the copy chord) and on `reset`.
    StaticSelectionRange (*revalidate)(void* user, Node& root) = nullptr;
};

} // namespace tessera::ui
