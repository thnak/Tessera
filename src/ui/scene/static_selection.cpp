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

#include "node_lookup.hpp"
#include "static_selection_bridge.hpp" // src/app, on this target's private include path
#include "static_selection_scope.hpp"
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
namespace {

using text::SelectionController;
using text::SelectionRange;
using text::SelectionTarget;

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
    SelectionController controller;
    // The pointer whose press owns the gesture in flight, 0 when none. The router guarantees it
    // asks for Drag only from that pointer; the bridge re-checks so a stale sequence cannot
    // extend a gesture it did not start.
    std::uint32_t gesture_pointer = 0;
    // The node whose PaintData decoration this bridge published last, resolved by id on every
    // use - never dereferenced raw across calls, so a destroyed node cannot dangle here.
    NodeId decorated_id = 0;
    // The scope snapshot from the last press that started a static selection (issue #1326 slice
    // 3a): plain data for the cross-node slices, captured at press and read by nothing yet.
    // Cleared on a press that names no candidate, so a stale snapshot never outlives the gesture
    // that took it; capacity is retained across captures (clear() keeps it).
    ScopeSnapshot scope;
};

const style::ComputedStyle& empty_style() {
    static const style::ComputedStyle none;
    return none;
}

// The host's current provider through the slot (see BridgeState::styles_slot): re-read on
// every call because rebuilds replace the object. Null when no host lent one.
paint::StyleProvider* styles_of(const BridgeState& state) {
    return state.styles_slot != nullptr ? *state.styles_slot : nullptr;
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
    const std::optional<text::TextHit> hit =
        paint::text_node_hit(node, style_of(state, node), bounds, x, y, state.metrics);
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
    // The controller only reads style/constraints/metrics when no caret was resolved above;
    // with one resolved they are inert, and supplying the painted ones keeps the fallback honest
    // for a caller that clears `caret`.
    target.style = text::text_style_from(style_of(state, node));
    target.constraints.wrap = node.paint_data()->wrap == PaintWrap::Wrap;
    target.constraints.max_width = std::max(0.0f, node.world_bounds().width);
    if (state.metrics != nullptr) {
        target.metrics = state.metrics->metrics(target.style);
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
    const bool unchanged = data->decoration().has_value() && *data->decoration() == decoration;
    if (unchanged) {
        return false;
    }
    data->decoration_mut() = std::move(decoration);
    node.set_paint_data(std::move(*data));
    return true;
}

// Clears the decoration this bridge published on an earlier node, resolved by id under `root`.
// A no-op when that node is gone - nothing of it remains to repaint.
void clear_decorated(BridgeState& state, Node& root) {
    if (state.decorated_id == 0) {
        return;
    }
    if (Node* node = find_node_in(root, state.decorated_id)) {
        (void)publish(*node, SelectionRange{});
    }
    state.decorated_id = 0;
}

// The settled range, re-read against the live scene: the node must still exist under `root`,
// still be rendered and selectable, still carry the same text (by candidate shape), and the
// range must still fit it. Anything else drops the selection and clears its decoration.
StaticSelectionRange revalidate_state(BridgeState& state, Node& root) {
    const SelectionRange& range = state.controller.range();
    if (range.start.node == 0) {
        return {};
    }
    Node* node = find_node_in(root, range.start.node);
    bool alive = node != nullptr && node->rendered() && is_candidate(*node);
    if (alive) {
        const std::string* text = text_of(*node);
        alive = text != nullptr && range.end.offset <= text->size() &&
                range.start.offset <= range.end.offset;
    }
    if (!alive) {
        state.controller.clear();
        state.gesture_pointer = 0;
        clear_decorated(state, root);
        return {};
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
                                std::uint32_t pointer_id, float x, float y, std::uint32_t clicks) {
    auto* state = static_cast<BridgeState*>(user);
    switch (action) {
    case StaticSelectionAction::Press: {
        // A new press replaces whatever settled before it, wherever it landed: the previous
        // node's decoration clears first, so two nodes never paint a selection at once.
        clear_decorated(*state, root);
        state->gesture_pointer = pointer_id;
        Node* node = nullptr;
        // The press target was hit-tested by the router; re-resolve it under this root by
        // hit-testing the same point, so a node removed between the router's hit and here (a
        // handler ahead of us in the same dispatch) fails soft instead of dangling.
        node = root.hit_test_deep(x, y);
        if (node == nullptr || !is_candidate(*node)) {
            state->controller.clear();
            return {};
        }
        SelectionTarget target = target_for(*state, *node, x, y);
        if (!target.caret.has_value() && target.user_select != UserSelect::All) {
            state->controller.clear();
            return {};
        }
        (void)state->controller.press(target, clicks);
        (void)publish(*node, state->controller.range());
        if (state->controller.range().start.node != 0) {
            state->decorated_id = node->id();
        }
        // Capture the scope snapshot for the cross-node slices (issue #1326 slice 3a). Gated to
        // presses that actually started a selection on a candidate: a press on chrome or empty
        // scene must not pay a whole-tree walk, and a snapshot taken here is exactly the scope a
        // later cross-node drag or Ctrl+A would resolve against. Nothing reads it yet; capture
        // refusal (too deep, too many candidates) leaves an empty snapshot and changes nothing.
        if (state->controller.range().start.node != 0) {
            (void)collect_scope_snapshot(state->scope, root, styles_of(*state));
        } else {
            state->scope.clear();
        }
        return plain(state->controller.range());
    }
    case StaticSelectionAction::Drag: {
        if (state->gesture_pointer == 0 || pointer_id != state->gesture_pointer ||
            !state->controller.dragging()) {
            return plain(state->controller.range());
        }
        const NodeId anchor = state->controller.range().start.node;
        Node* node = find_node_in(root, anchor);
        if (node == nullptr) {
            // Removed mid-drag: end the gesture and keep the range readable-by-id only until
            // revalidate clears it (see the file header). Nothing is dereferenced here.
            state->controller.release();
            state->gesture_pointer = 0;
            return plain(state->controller.range());
        }
        if (!is_candidate(*node)) {
            state->controller.clear();
            state->gesture_pointer = 0;
            (void)publish(*node, SelectionRange{});
            if (state->decorated_id == node->id()) {
                state->decorated_id = 0;
            }
            return {};
        }
        SelectionTarget target = target_for(*state, *node, x, y);
        const bool changed = state->controller.drag(target);
        if (changed) {
            (void)publish(*node, state->controller.range());
        }
        return plain(state->controller.range());
    }
    case StaticSelectionAction::Release: {
        if (pointer_id == state->gesture_pointer) {
            state->gesture_pointer = 0;
        }
        state->controller.release();
        return plain(state->controller.range());
    }
    case StaticSelectionAction::Copy: {
        const SelectionRange& range = state->controller.range();
        if (!range.is_readable() || state->clipboard == nullptr) {
            return plain(range);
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

} // namespace

StaticSelectionBridge make_static_selection_bridge(paint::StyleProvider* const* styles_slot,
                                                   const paint::PaintTextMetricsSource* metrics,
                                                   hal::Clipboard* clipboard) {
    // The state outlives the bridge: the installing host owns it and clears the bridge from the
    // router before destroying it (the same borrowed contract as the host services).
    auto* state = new BridgeState{styles_slot, metrics, clipboard,      SelectionController{},
                                  0,           0,       ScopeSnapshot{}};
    StaticSelectionBridge bridge;
    bridge.user = state;
    bridge.candidate = &candidate_hook;
    bridge.apply = &apply_hook;
    bridge.revalidate = &revalidate_hook;
    return bridge;
}

void destroy_static_selection_bridge(StaticSelectionBridge& bridge) {
    delete static_cast<BridgeState*>(bridge.user);
    bridge = StaticSelectionBridge{};
}

namespace detail {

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
