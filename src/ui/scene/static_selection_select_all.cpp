// SPDX-License-Identifier: MIT
//
// Ctrl+A scope selection behind the static-selection bridge (issue #1326 slice 3b): the
// select-all chord captures a scope snapshot over the anchor's selection scope and installs the
// snapshot's full extent as the settled selection. The press/drag/copy half of the bridge lives
// in `static_selection.cpp`; this TU owns only the chord (plus the decoration publish it needs),
// continuing the 3a scope-TU split so neither file crosses its size budget.
//
// The anchor. The chord carries no pointer point, so the bridge names it through its dedicated
// `select_all` hook (static_selection.hpp): the router resolves the anchor - focused node, else
// hovered node, else 0 for the scene root - and hands its id across the seam. The bridge
// re-resolves that id under the current root on every chord and never dereferences a stored
// pointer: a node removed since the router resolved it fails soft to the whole-window scope
// instead of dangling.
//
// Representability. The controller holds one node's range, so a multi-node extent is installed
// only as far as that representation reaches: the FIRST covered node's bytes become the
// controller range (so slice 2's decoration publish, revalidate and single-node copy keep
// working byte-identically on that node), and the rest of the extent is carried as plain-data
// indices on the router-visible range, resolved against this bridge's snapshot only in this TU.
// Slice 3c's fan-out (`publish_extent` in static_selection_extent.cpp) paints every covered
// node and the copy-join writes the joined text; this TU still installs the same first-segment
// controller range, now followed by the extent fields + fan-out publish the drag path shares.

#include "node_lookup.hpp"
#include "static_selection_bridge.hpp" // src/app, on this target's private include path
#include "static_selection_extent.hpp"
#include "static_selection_scope.hpp"
#include "static_selection_state.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/static_selection.hpp"
#include "tessera/ui/text/selection_controller.hpp"

#include <optional>
#include <utility>
#include <vector>

namespace tessera::ui {
namespace {

using text::SelectionRange;

// The scope root the chord captures over for `anchor`: its contiguous-contain run top, else the
// whole window (`root`). `selection_scope_root` walks ancestors by identity, so the result is
// re-resolved under `root` by id before use - an anchor from another scene must not capture the
// stranger's subtree.
Node& scope_root_for(Node& root, const Node& anchor) {
    if (const Node* scope = selection_scope_root(anchor)) {
        if (Node* resolved = find_node_in(root, scope->id())) {
            return *resolved;
        }
    }
    return root;
}

} // namespace

// The bridge's `select_all` hook (static_selection.hpp), defined here; declared in
// static_selection.cpp beside the factory that wires it. `user` is the BridgeState the factory
// owns, exactly as `apply`'s is.
StaticSelectionRange select_all_hook(void* user, Node& root, NodeId anchor_id) {
    auto& state = *static_cast<BridgeState*>(user);
    // A new chord replaces whatever settled before it, wherever it landed: every decoration
    // this bridge published clears first (single-node and extent fan-out alike).
    clear_all_decorations(state, root);
    state.extent_installed = false;
    state.have_press_entry = false;
    state.touch_handles = false; // a keyboard chord shows no grab dots

    Node* anchor = anchor_id != 0 ? find_node_in(root, anchor_id) : nullptr;
    Node& scope_root = anchor != nullptr ? scope_root_for(root, *anchor) : root;

    // Capture at chord time: the snapshot names the scope's candidates as they are now (`none`
    // islands never enter it, by the collector's predicate), and the extent is resolved against
    // this fresh capture, never a stale press-time one. A refused capture (depth/entry caps,
    // duplicate ids) installs nothing and leaves the chord to the app.
    if (!collect_scope_snapshot(state.scope, scope_root, styles_of(state))) {
        state.controller.clear();
        return {};
    }
    const auto count = static_cast<std::uint32_t>(state.scope.entries.size());
    if (count == 0) {
        state.controller.clear();
        return {};
    }

    // The anchor segment: the first entry's whole text, installed in the controller so the
    // single-node machinery (decoration, revalidate) reads it exactly as a press-installed
    // range. An `All` press is the controller's own whole-element install; reusing it with a
    // hand-built target keeps one whole-range writer. `gesture` stays All afterwards, so a
    // following drag cannot shrink it - the press path clears `extent_installed` before any
    // drag can run, so this never leaks into the single-node flow.
    const ScopeEntry& first = state.scope.entries.front();
    Node* first_node = find_node_in(root, first.id);
    if (first_node == nullptr) {
        state.controller.clear();
        return {};
    }
    const std::optional<PaintData>& data = first_node->paint_data();
    text::SelectionTarget target;
    target.node = first.id;
    target.text = data.has_value() ? std::string_view(data->text) : std::string_view{};
    target.selectable = true;
    target.user_select = UserSelect::All;
    (void)state.controller.press(target);
    if (!state.controller.range().is_readable()) {
        state.controller.clear();
        return {};
    }
    // The extent fields (slice 3c): the whole snapshot, first segment [0, size). The fan-out
    // publish paints every covered node; a covered endpoint that gained spans at publish
    // time drops the whole extent (publish_extent's documented posture).
    state.extent_first = 0;
    state.extent_begin = 0;
    state.extent_last = count - 1;
    state.extent_end = state.controller.range().end.offset;
    state.extent_installed = true;
    state.selection_serial = 0; // an extent carries per-entry serials instead
    if (!publish_extent(state, root)) {
        return {};
    }
    ++state.selection_epoch;
    return extent_range_of(state);
}

bool extent_still_valid(const BridgeState& state, Node& root) {
    if (!state.extent_installed || state.scope.entries.empty()) {
        return false;
    }
    // Every covered entry of the installed extent must still be alive (same node, same serial):
    // a later entry that left the scene or was rebuilt under the same id kills the whole extent
    // rather than leaving the anchor segment claiming a scope that no longer holds. An entry
    // whose text shrank still validates (validate clamps); the copy and paint readers re-read
    // live text, so a shrink narrows the segment honestly.
    for (std::uint32_t index = state.extent_first; index <= state.extent_last; ++index) {
        if (!validate_scope_offset(state.scope, root, index, 0).alive) {
            return false;
        }
    }
    return true;
}

namespace detail {

// The test seam (static_selection_bridge.hpp): runs the 3a collector through the bridge's
// provider and reads entries back as probe tuples. Lives here beside the other snapshot readers;
// the press path's own capture is covered through the router in the slice-2 scope tests.
bool capture_scope_for_test(const StaticSelectionBridge& bridge, const Node& root,
                            std::vector<ScopeProbeEntry>& entries) {
    entries.clear();
    auto* state = static_cast<BridgeState*>(bridge.user);
    if (state == nullptr) {
        return false;
    }
    const bool captured = collect_scope_snapshot(state->scope, root, styles_of(*state));
    entries.reserve(state->scope.entries.size());
    for (const ScopeEntry& entry : state->scope.entries) {
        entries.push_back(
            ScopeProbeEntry{entry.id, entry.serial, entry.text_bytes, entry.block_before});
    }
    return captured;
}

ScopeProbeValidation validate_scope_for_test(const StaticSelectionBridge& bridge, const Node& root,
                                             std::uint32_t entry_index, std::size_t offset) {
    auto* state = static_cast<BridgeState*>(bridge.user);
    if (state == nullptr) {
        return {};
    }
    const ScopeValidation validation =
        validate_scope_offset(state->scope, root, entry_index, offset);
    return ScopeProbeValidation{validation.alive, validation.clamped_offset};
}

ExtentProbe extent_probe_for_test(const StaticSelectionBridge& bridge) {
    auto* state = static_cast<BridgeState*>(bridge.user);
    if (state == nullptr) {
        return {};
    }
    return ExtentProbe{state->publish_count, state->press_entry, state->press_offset,
                       state->have_press_entry, state->scope.entries.size()};
}

StaticSelectionRange selection_for_test(const StaticSelectionBridge& bridge) {
    auto* state = static_cast<BridgeState*>(bridge.user);
    if (state == nullptr) {
        return {};
    }
    if (state->extent_installed) {
        return extent_range_of(*state);
    }
    const text::SelectionRange& range = state->controller.range();
    if (range.start.node == 0 || range.start.node != range.end.node) {
        return {};
    }
    return StaticSelectionRange{range.start.node, range.start.offset, range.end.offset};
}

} // namespace detail

} // namespace tessera::ui
