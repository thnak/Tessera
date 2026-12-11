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
// Slice 3c grows the controller to true cross-node ranges; until then the covered nodes past the
// first paint no selection (paint fans out per node in 3c, not here) and copying an extent is an
// honest no-op: copying only the first node's segment while claiming the whole extent would
// silently truncate what the user selected. The extent's copy-join and paint fan-out land with
// 3c's controller.

#include "node_lookup.hpp"
#include "static_selection_bridge.hpp" // src/app, on this target's private include path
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

// Publishes `range` onto `node`'s decoration (the bridge's one publish rule, mirrored from
// static_selection.cpp): a readable range sets selection_begin/end with the caret hidden at the
// range end; anything else removes the decoration. Returns true when the payload changed.
bool publish_selection(Node& node, const SelectionRange& range) {
    std::optional<PaintData> data = node.paint_data();
    if (!data.has_value() || data->kind != PaintKind::Text) {
        return false;
    }
    const bool readable =
        range.is_readable() && range.start.node == node.id() && data->spans().empty();
    if (!readable) {
        if (!data->decoration().has_value()) {
            return false;
        }
        data->decoration_mut() = std::nullopt;
        node.set_paint_data(std::move(*data));
        return true;
    }
    TextDecoration decoration;
    decoration.caret_byte_offset = range.end.offset;
    decoration.caret_visible = false;
    decoration.selection_begin = range.start.offset;
    decoration.selection_end = range.end.offset;
    const bool unchanged = data->decoration().has_value() && *data->decoration() == decoration;
    if (unchanged) {
        return false;
    }
    data->decoration_mut() = std::move(decoration);
    node.set_paint_data(std::move(*data));
    return true;
}

// Clears the decoration this bridge published on an earlier node, resolved by id under `root`.
void clear_decorated_in(BridgeState& state, Node& root) {
    if (state.decorated_id == 0) {
        return;
    }
    if (Node* node = find_node_in(root, state.decorated_id)) {
        (void)publish_selection(*node, SelectionRange{});
    }
    state.decorated_id = 0;
}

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
    // A new chord replaces whatever settled before it, wherever it landed: the previous node's
    // decoration clears first, exactly as a press does, so two nodes never paint at once.
    clear_decorated_in(state, root);
    state.extent_installed = false;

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
    (void)publish_selection(*first_node, state.controller.range());
    state.decorated_id = first_node->id();
    state.extent_installed = true;

    StaticSelectionRange installed;
    installed.node = first.id;
    installed.begin = 0;
    installed.end = state.controller.range().end.offset;
    installed.extent = true;
    installed.scope_first = 0;
    installed.scope_last = count - 1;
    return installed;
}

bool extent_still_valid(const BridgeState& state, Node& root) {
    if (!state.extent_installed || state.scope.entries.empty()) {
        return false;
    }
    // The anchor segment only: the installed controller range is the first entry's bytes, and
    // revalidate_state already judged it (alive, candidate, fits). The extent past it is checked
    // entry by entry here so revalidate can refuse a scope whose later entries died (left the
    // scene, rebuilt under the same id) instead of keeping a range that claims text that is no
    // longer there. An entry whose text shrank still validates (validate clamps); the copy and
    // paint readers in 3c re-read live text, so a shrink narrows the segment honestly.
    for (std::uint32_t index = 0; index < state.scope.entries.size(); ++index) {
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

} // namespace detail

} // namespace tessera::ui
