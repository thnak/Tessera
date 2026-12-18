// SPDX-License-Identifier: MIT
//
// Static-text selection behind the router's borrowed seam (issue #1326 slice 2): the pure
// `text::SelectionController` plus the paint geometry plus the decoration publish, in the one
// library (`tessera_app`) that links paint, text-edit and the hal clipboard together. The router
// (`tessera_scene`) sees only plain data - node ids and byte offsets - through
// `StaticSelectionBridge`; everything that would invert that link graph lives here.
//
// Geometry: the caret for a press/drag point comes from `paint::text_node_hit`, the same
// content-box resolution paint uses (padding, wrap, vertical centring, per-line alignment,
// baseline shift), never a second derivation. The controller accepts it through
// `SelectionTarget::caret` (slice 2's minimal seam), so a centred label hits the glyph paint
// actually drew under the point.
//
// Spanned text is gated: `paint_text_lines` routes a node with spans AND a decoration away from
// `paint_spanned_text` into the single-run decoration painter, which would silently drop every
// span's styling. Publishing a decoration on a spanned node is therefore refused here - the node
// is not a candidate, and a settled range on a node that later gains spans is cleared on
// revalidate. Per-span selection paint is a later slice.
//
// Lifecycle: a settled range is re-read against the live scene on copy and on router reset
// (`revalidate`): a node that left the scene, went hidden (`rendered()` false), became
// unselectable, gained spans, or whose text shrank past the range loses its selection and its
// published decoration. Mid-drag removal is deliberately simpler: the drag resolves its node by
// id under the root it was handed and, finding it gone, ends the gesture without touching the
// (possibly destroyed) subtree - the surviving decoration is cleared by that same revalidate on
// the next copy/reset, and the node itself is gone either way.
//
// Cross-node extents (issue #1326 slices 3b-3c): a Ctrl+A scope selection and a drag that
// crossed into another snapshot entry both install the extent form (`static_selection_extent.cpp`
// owns the shared publish/copy-join rules). The controller holds the extents first-entry segment
// only - bounds, revalidate, single-node copy machinery all keep reading it - while the extent
// indices on the router-visible range plus this bridge's snapshot name the whole selection.
// Copying an extent joins its live segments (slice 3c); a dead covered entry or an oversize
// join writes nothing and leaves the selection standing. A settled extent whose covered entry
// left the scene is dropped whole by revalidate (`extent_still_valid` in the select-all TU).
// The extent past the first node paints through `publish_extent`'s fan-out (slice 3c); the
// single-node publish below stays for the one-node flow.
#include "node_lookup.hpp"
#include "static_selection_bridge.hpp" // src/app, on this target's private include path
#include "static_selection_drag.hpp"
#include "static_selection_extent.hpp"
#include "static_selection_handles.hpp"
#include "static_selection_scope.hpp"
#include "static_selection_state.hpp"
#include "tessera/hal/clipboard.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/paint/text_field_geometry.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/static_selection.hpp"
#include "tessera/ui/text/selection_controller.hpp"

#include <algorithm>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>

namespace tessera::ui {

// The host's current provider through the slot (see BridgeState::styles_slot): re-read on
// every call because rebuilds replace the object. Null when no host lent one. Defined here so
// both bridge TUs (this one and static_selection_select_all.cpp) share one slot re-read.
paint::StyleProvider* styles_of(const BridgeState& state) {
    return state.styles_slot != nullptr ? *state.styles_slot : nullptr;
}

// The lent metrics source through its slot (see BridgeState::metrics_slot): re-read on every
// hit because the window driver clears and re-lends it around text-stack generations (slice
// T4). Null when no host lent one, which `text_node_hit` reads as the deterministic stub.
const paint::PaintTextMetricsSource* metrics_of(const BridgeState& state) {
    return state.metrics_slot != nullptr ? *state.metrics_slot : nullptr;
}

// Every entry of an installed extent still alive (same node, same construction serial) under
// `root`? Defined in static_selection_select_all.cpp beside the install that writes the
// snapshot; `revalidate_state` below is its only caller here.
bool extent_still_valid(const BridgeState& state, Node& root);

namespace {

using text::SelectionRange;
using text::SelectionTarget;

const style::ComputedStyle& empty_style() {
    static const style::ComputedStyle none;
    return none;
}

const style::ComputedStyle& style_of(BridgeState& state, const Node& node) {
    paint::StyleProvider* const styles = styles_of(state);
    return styles != nullptr ? styles->resolve(node) : empty_style();
}

// The node's painted text, or nullopt when it carries no text payload at all.
const std::string* text_of(const Node& node) {
    const std::optional<PaintData>& data = node.paint_data();
    if (!data.has_value() || data->kind != PaintKind::Text) {
        return nullptr;
    }
    return &data->text;
}

// A static selection candidate: element kind Text, painted non-empty text, no inline spans (the
// gate above), and the inherited `user-select` policy allows it. Editable kinds are excluded by
// the kind check - a field owns its own selection and its own Ctrl+C.
bool is_candidate(const Node& node) {
    if (node.element_kind() != ElementKind::Text) {
        return false;
    }
    const std::string* text = text_of(node);
    if (text == nullptr || text->empty()) {
        return false;
    }
    if (!node.paint_data()->spans().empty()) {
        return false;
    }
    return node.text_selection_allowed();
}

// The caret byte offset for a world point over `node`, through paint's own resolution.
std::optional<std::size_t> caret_at(BridgeState& state, const Node& node, float x, float y) {
    const rhi::Rect bounds = node.world_bounds();
    const paint::PaintTextMetricsSource* const metrics = metrics_of(state);
    const auto* const feature_values = font_feature_values_of(state);
    const std::optional<text::TextHit> hit =
        paint::text_node_hit(node, style_of(state, node), bounds, x, y, metrics, feature_values);
    if (!hit.has_value()) {
        return std::nullopt;
    }
    return hit->byte_offset;
}

SelectionTarget target_for(BridgeState& state, const Node& node, float x, float y) {
    SelectionTarget target;
    target.node = node.id();
    target.text = *text_of(node);
    target.x = x;
    target.y = y;
    target.selectable = node.text_selection_allowed();
    target.user_select = node.user_select();
    target.caret = caret_at(state, node, x, y);
    // The controller only reads style/constraints/metrics when no caret was resolved above; with
    // one resolved they are inert, and the painted ones keep the fallback honest.
    target.style = text::text_style_from(style_of(state, node), font_feature_values_of(state));
    target.constraints.wrap = node.paint_data()->wrap == PaintWrap::Wrap;
    target.constraints.max_width = std::max(0.0f, node.world_bounds().width);
    if (const paint::PaintTextMetricsSource* const metrics = metrics_of(state);
        metrics != nullptr) {
        target.metrics = metrics->metrics(target.style);
    }
    return target;
}

StaticSelectionRange plain(const SelectionRange& range) {
    if (range.start.node == 0 || range.start.node != range.end.node) {
        return {};
    }
    return StaticSelectionRange{range.start.node, range.start.offset, range.end.offset};
}

// Publishes `range` onto `node`'s decoration, clearing whatever this bridge published before.
// A readable range sets selection_begin/end (the caret sits at the range end, hidden: static
// text shows no blink caret); anything else removes the decoration entirely, which is also what
// routes a spanned node back to `paint_spanned_text`. Returns true when the payload changed.
bool publish(Node& node, const SelectionRange& range) {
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
    // A settled static selection shows both touch handles (issue #1326 tail); the drag publishes
    // through this same function, so the dots follow every endpoint change.
    decoration.show_start_handle = true;
    decoration.show_end_handle = true;
    const bool unchanged = data->decoration().has_value() && *data->decoration() == decoration;
    if (unchanged) {
        return false;
    }
    data->decoration_mut() = std::move(decoration);
    node.set_paint_data(std::move(*data));
    return true;
}

// The settled range, re-read against the live scene: the node must still exist under `root`,
// still be rendered and selectable, still carry the same text (by candidate shape), and the
// range must still fit it. Anything else drops the selection and clears its decoration. An
// installed extent (slice 3b) additionally requires every covered snapshot entry still alive -
// a later entry that left the scene or was rebuilt under the same id kills the whole extent
// rather than leaving the anchor segment claiming a scope that no longer holds.
StaticSelectionRange revalidate_state(BridgeState& state, Node& root) {
    const SelectionRange& range = state.controller.range();
    if (range.start.node == 0) {
        state.extent_installed = false;
        return {};
    }
    Node* node = find_node_in(root, range.start.node);
    bool alive = node != nullptr && node->rendered() && is_candidate(*node);
    if (alive) {
        const std::string* text = text_of(*node);
        alive = text != nullptr && range.end.offset <= text->size() &&
                range.start.offset <= range.end.offset;
    }
    // A rebuilt node wearing the captured id is a different node: the range's bytes name text
    // that may no longer exist at those offsets, so the serial mismatch kills the selection
    // (issue #1326 tail T3b). Extents carry per-entry serials and check them in
    // `extent_still_valid`.
    if (alive && !state.extent_installed && state.selection_serial != 0 &&
        node->serial() != state.selection_serial) {
        alive = false;
    }
    if (alive && state.extent_installed) {
        alive = extent_still_valid(state, root);
    }
    if (!alive) {
        state.controller.clear();
        state.extent_installed = false;
        state.selection_serial = 0;
        state.gesture_pointer = 0;
        state.drag_active = false;
        state.handle_drag = BridgeState::Handle::None;
        state.autoscroll_id = 0;
        clear_all_decorations(state, root);
        state.have_press_entry = false;
        ++state.selection_epoch;
        return {};
    }
    if (state.extent_installed) {
        // The decoration follows the (possibly re-laid-out) text: republish the fan-out so a
        // resize or restyle that moved glyphs does not strand fills at old offsets. The gate
        // inside publish_extent is unconditional (revalidate is a read path, not a move), so
        // a settled extent always republishes its current tuple here.
        if (!publish_extent(state, root)) {
            return {};
        }
        return extent_range_of(state);
    }
    // The decoration follows the (possibly re-laid-out) text: republish so a resize or restyle
    // that moved the glyphs does not strand the fill at the old offsets.
    (void)publish(*node, range);
    state.decorated_id = node->id();
    return plain(range);
}

bool candidate_hook(void* user, const Node& node) {
    (void)user;
    return is_candidate(node);
}

StaticSelectionRange apply_hook(void* user, Node& root, StaticSelectionAction action,
                                std::uint32_t pointer_id, float x, float y, std::uint32_t clicks,
                                PointerKind pointer_kind) {
    auto* state = static_cast<BridgeState*>(user);
    switch (action) {
    case StaticSelectionAction::Press: {
        // A touch press on a grab dot drags one endpoint of the settled selection instead of
        // starting a new one (issue #1326 tail, G-02). The settled range, its decoration and the
        // extent snapshot all stay: only the pressed endpoint moves, with the other as anchor.
        if (pointer_kind == PointerKind::Touch &&
            (state->extent_installed || state->controller.range().is_readable())) {
            BridgeState::Handle handle = BridgeState::Handle::None;
            if (hit_selection_handle(*state, root, x, y, handle)) {
                const StaticSelectionRange grabbed =
                    begin_handle_drag(*state, root, pointer_id, handle);
                state->drag_x = x;
                state->drag_y = y;
                state->drag_active = true;
                return grabbed;
            }
        }
        // A new press replaces whatever settled before it, wherever it landed: every node this
        // bridge decorated clears first (single-node and extent fan-out alike), so two
        // selections never paint at once. The extent bookkeeping resets with it, so the
        // single-node flow and the extent form never mix across a press (slice 3c rule:
        // a fresh press always re-enters the single-node flow).
        state->extent_installed = false;
        clear_all_decorations(*state, root);
        state->have_press_entry = false;
        state->selection_serial = 0;
        state->gesture_pointer = pointer_id;
        state->handle_drag = BridgeState::Handle::None;
        state->drag_x = x;
        state->drag_y = y;
        state->drag_active = true;
        state->autoscroll_id = 0;
        Node* node = nullptr;
        // The press target was hit-tested by the router; re-resolve it under this root by
        // hit-testing the same point, so a node removed between the router's hit and here (a
        // handler ahead of us in the same dispatch) fails soft instead of dangling.
        node = root.hit_test_deep(x, y);
        if (node == nullptr || !is_candidate(*node)) {
            state->controller.clear();
            state->scope.clear();
            ++state->selection_epoch;
            return {};
        }
        SelectionTarget target = target_for(*state, *node, x, y);
        if (!target.caret.has_value() && target.user_select != UserSelect::All) {
            state->controller.clear();
            state->scope.clear();
            ++state->selection_epoch;
            return {};
        }
        (void)state->controller.press(target, clicks);
        (void)publish(*node, state->controller.range());
        if (state->controller.range().start.node != 0) {
            state->decorated_id = node->id();
            // Pin the construction serial the range was captured against (issue #1326 tail
            // T3b): the accessibility description must not serve these offsets for a rebuilt
            // node wearing the same id.
            state->selection_serial = node->serial();
            ++state->selection_epoch;
        }
        // Capture the scope snapshot for cross-node drags (issue #1326 slices 3a-3c). The
        // capture root is the press node's contain-scope top when it has one, else the scene
        // root: a drag must not cross a contain boundary the press started inside (the
        // contain clamp, slice 3c note - the snapshot's index bounds then enforce it for
        // free). Gated to presses that actually started a selection on a candidate: a press
        // on chrome or empty scene must not pay a whole-tree walk. Ctrl+A re-captures at
        // chord time over the resolved scope (slice 3b), so this press capture only serves
        // this gesture's drag; capture refusal (too deep, too many candidates) leaves an
        // empty snapshot and changes nothing beyond cross-node drags.
        if (state->controller.range().start.node != 0) {
            Node* capture_root = &root;
            if (const Node* scope_top = selection_scope_root(*node)) {
                if (Node* resolved = find_node_in(root, scope_top->id())) {
                    capture_root = resolved;
                }
            }
            (void)collect_scope_snapshot(state->scope, *capture_root, styles_of(*state));
            if (const auto press_index = state->scope.index_of(node->id())) {
                state->press_entry = *press_index;
                state->press_offset = target.caret.value_or(state->controller.range().start.offset);
                state->have_press_entry = true;
            } else {
                state->have_press_entry = false;
            }
        } else {
            state->scope.clear();
            state->have_press_entry = false;
        }
        return plain(state->controller.range());
    }
    case StaticSelectionAction::Drag: {
        // The cross-node drag (hit resolution, snapshot endpoint, fan-out gate) lives in
        // static_selection_drag.cpp beside the single-node drag it falls back to; this TU
        // keeps the press/copy/revalidate brief slice 3b split it for.
        state->drag_x = x;
        state->drag_y = y;
        state->drag_active = true;
        if (state->handle_drag != BridgeState::Handle::None) {
            // A handle drag moves one endpoint. Its dot hangs below the line, so the pointer is
            // usually outside the text box; resolve the endpoint's own node instead of the hit
            // test (the extent form has its own endpoint rule, the single-node form reads the
            // controller's anchor).
            if (state->extent_installed) {
                return drag_handle_extent(*state, root, x, y);
            }
            if (Node* const anchor = find_node_in(root, state->controller.range().start.node);
                anchor != nullptr) {
                return drag_single_node(*state, root, *anchor, x, y);
            }
            return plain(state->controller.range());
        }
        return drag_extent(*state, root, pointer_id, x, y);
    }
    case StaticSelectionAction::Release: {
        if (pointer_id == state->gesture_pointer) {
            state->gesture_pointer = 0;
        }
        state->drag_active = false;
        state->handle_drag = BridgeState::Handle::None;
        state->autoscroll_id = 0;
        state->controller.release();
        return state->extent_installed ? extent_range_of(*state) : plain(state->controller.range());
    }
    case StaticSelectionAction::SelectAll: {
        // Routed through the dedicated `select_all` hook, never `apply` (see static_selection.hpp):
        // the chord carries no point, and `apply`'s (x, y) must not become a covert anchor channel.
        return {};
    }
    case StaticSelectionAction::Copy: {
        const SelectionRange& range = state->controller.range();
        if (!range.is_readable() || state->clipboard == nullptr) {
            return state->extent_installed ? extent_range_of(*state) : plain(range);
        }
        if (state->extent_installed) {
            // Slice 3c copy-join: assemble the owned string from the snapshot's live
            // segments (see static_selection_extent.cpp for the joining rules). Any dead
            // covered entry or an oversize join fails the whole copy - the clipboard keeps
            // its previous contents and the selection stands.
            std::string joined;
            if (!join_extent_copy(*state, root, joined) || joined.empty()) {
                return extent_range_of(*state);
            }
            const std::expected<void, hal::ClipboardError> written =
                state->clipboard->write_text(joined);
            (void)written;
            return extent_range_of(*state);
        }
        Node* node = find_node_in(root, range.start.node);
        if (node == nullptr) {
            return plain(range);
        }
        const std::string* text = text_of(*node);
        if (text == nullptr) {
            return plain(range);
        }
        const std::string_view copied = text::copy_text(*text, range);
        if (copied.empty()) {
            return plain(range);
        }
        // The 64 KiB bound is the clipboard's own: an oversize write fails as a value
        // (TooLarge) and leaves the previous clipboard contents untouched. A failed write
        // still reports the range (the copy chord should not fall through to other defaults
        // on a clipboard hiccup), but the expected is consumed, never cast away.
        const std::expected<void, hal::ClipboardError> written =
            state->clipboard->write_text(copied);
        (void)written;
        return plain(range);
    }
    }
    return {};
}

StaticSelectionRange revalidate_hook(void* user, Node& root) {
    return revalidate_state(*static_cast<BridgeState*>(user), root);
}

bool handle_hit_hook(void* user, Node& root, float x, float y) {
    auto* state = static_cast<BridgeState*>(user);
    if (state == nullptr ||
        (!state->extent_installed && !state->controller.range().is_readable())) {
        return false;
    }
    BridgeState::Handle handle = BridgeState::Handle::None;
    return hit_selection_handle(*state, root, x, y, handle);
}

} // namespace

// The select-all hook lives in static_selection_select_all.cpp (slice 3b's TU split); declared
// here at namespace scope so the factory below wires one name.
StaticSelectionRange select_all_hook(void* user, Node& root, NodeId anchor_id);

// The accessibility description/update hooks live in static_selection_accessible.cpp (issue
// #1326 tail T3b); declared here so the factory wires them with the rest.
bool describe_selection_hook(void* user, Node& root, StaticSelectionSnapshot& out);
StaticSelectionRange set_selection_hook(void* user, Node& root, NodeId id, std::size_t anchor,
                                        std::size_t focus);

StaticSelectionBridge
make_static_selection_bridge(paint::StyleProvider* const* styles_slot,
                             const paint::PaintTextMetricsSource* const* metrics_slot,
                             hal::Clipboard* clipboard) {
    // The state outlives the bridge: the installing host owns it and clears the bridge from the
    // router before destroying it (the same borrowed contract as the host services). The
    // aggregate below fills only the borrowed pointers and identity fields; the controller and
    // snapshot default-construct.
    auto* state = new BridgeState{};
    state->styles_slot = styles_slot;
    state->metrics_slot = metrics_slot;
    state->clipboard = clipboard;
    StaticSelectionBridge bridge;
    bridge.user = state;
    bridge.candidate = &candidate_hook;
    bridge.apply = &apply_hook;
    bridge.select_all = &select_all_hook;
    bridge.revalidate = &revalidate_hook;
    bridge.handle_hit = &handle_hit_hook;
    bridge.describe_selection = &describe_selection_hook;
    bridge.set_selection = &set_selection_hook;
    return bridge;
}

void destroy_static_selection_bridge(StaticSelectionBridge& bridge) {
    delete static_cast<BridgeState*>(bridge.user);
    bridge = StaticSelectionBridge{};
}

// The `detail::` test probes (capture/validate over the bridge's snapshot) live in
// static_selection_select_all.cpp beside the other snapshot readers, keeping this TU at its
// press/drag/copy brief.

} // namespace tessera::ui
