// SPDX-License-Identifier: MIT
//
// Cross-node drag resolution for static-text selection (issue #1326 slice 3c): the slice-2
// single-node drag (kept byte-identical for same-entry endpoints) plus the controller sync a
// cross-entry drag needs. Split out of `static_selection.cpp` in slice 3c's TU split so the
// press/copy TU stays at its size budget; the fan-out publish and copy-join rules themselves
// live in `static_selection_extent.cpp`, shared with the Ctrl+A TU.

#include "node_lookup.hpp"
#include "static_selection_drag.hpp"
#include "static_selection_extent.hpp"
#include "static_selection_scope.hpp"
#include "tessera/ui/paint/text_field_geometry.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/static_selection.hpp"
#include "tessera/ui/text/selection_controller.hpp"

#include <algorithm>
#include <optional>
#include <utility>

namespace tessera::ui {
namespace {

using text::SelectionRange;
using text::SelectionTarget;

const std::string* text_of_local(const Node& node) {
    const std::optional<PaintData>& data = node.paint_data();
    if (!data.has_value() || data->kind != PaintKind::Text) {
        return nullptr;
    }
    return &data->text;
}

} // namespace

namespace {

// Mirrors the bridge's one publish rule (static_selection.cpp's `publish`, select-all TU's
// `publish_selection`): a readable range sets selection_begin/end with the caret hidden at
// the range end; anything else removes the decoration. Returns true when the payload changed.
bool publish_here(Node& node, const SelectionRange& range) {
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

StaticSelectionRange plain_here(const SelectionRange& range) {
    if (range.start.node == 0 || range.start.node != range.end.node) {
        return {};
    }
    return StaticSelectionRange{range.start.node, range.start.offset, range.end.offset};
}

const style::ComputedStyle& empty_style_here() {
    static const style::ComputedStyle none;
    return none;
}

const style::ComputedStyle& style_of_here(const BridgeState& state, const Node& node) {
    paint::StyleProvider* const styles = styles_of(state);
    return styles != nullptr ? styles->resolve(node) : empty_style_here();
}

std::optional<std::size_t> caret_at_here(BridgeState& state, const Node& node, float x, float y) {
    const rhi::Rect bounds = node.world_bounds();
    const paint::PaintTextMetricsSource* const metrics = metrics_of(state);
    const auto* const feature_values = font_feature_values_of(state);
    const std::optional<text::TextHit> hit = paint::text_node_hit(
        node, style_of_here(state, node), bounds, x, y, metrics, feature_values);
    if (!hit.has_value()) {
        return std::nullopt;
    }
    return hit->byte_offset;
}

SelectionTarget target_for_here(BridgeState& state, const Node& node, float x, float y) {
    SelectionTarget target;
    target.node = node.id();
    target.text = *text_of_local(node);
    target.x = x;
    target.y = y;
    target.selectable = node.text_selection_allowed();
    target.user_select = node.user_select();
    target.caret = caret_at_here(state, node, x, y);
    target.style = text::text_style_from(style_of_here(state, node), font_feature_values_of(state));
    target.constraints.wrap = node.paint_data()->wrap == PaintWrap::Wrap;
    target.constraints.max_width = std::max(0.0f, node.world_bounds().width);
    if (const paint::PaintTextMetricsSource* const metrics = metrics_of(state);
        metrics != nullptr) {
        target.metrics = metrics->metrics(target.style);
    }
    return target;
}

bool candidate_here(const Node& node) {
    if (node.element_kind() != ElementKind::Text) {
        return false;
    }
    const std::string* text = text_of_local(node);
    if (text == nullptr || text->empty()) {
        return false;
    }
    if (!node.paint_data()->spans().empty()) {
        return false;
    }
    return node.text_selection_allowed();
}

} // namespace

// Keeps the controller's range synced to the installed extents first-entry segment: the
// controller remains the single-node machinery's view (revalidate, release), while the extent
// indices carry the rest. A synthetic whole-segment press on the first entry's node - the same
// install SelectAll uses - so one whole-range writer owns the shape.
void sync_controller_to_extent(BridgeState& state, Node& root) {
    if (state.scope.entries.empty() || state.extent_first >= state.scope.entries.size()) {
        return;
    }
    const ScopeEntry& first = state.scope.entries[state.extent_first];
    Node* node = find_node_in(root, first.id);
    if (node == nullptr) {
        return;
    }
    const std::optional<PaintData>& data = node->paint_data();
    if (!data.has_value() || data->kind != PaintKind::Text) {
        return;
    }
    text::SelectionTarget segment;
    segment.node = first.id;
    segment.text = data->text;
    segment.selectable = true;
    segment.user_select = UserSelect::All;
    (void)state.controller.press(segment);
    // The controller's whole-element install pins [0, size); the extents first segment may
    // start mid-text (a backwards drag's anchor end). Re-pressing through the controller
    // cannot express [begin, size) directly, so nudge the range via a caret press + drag
    // within the node when the extent begins past 0.
    if (state.extent_begin > 0 && state.extent_first == state.extent_last) {
        SelectionTarget caret_target;
        caret_target.node = first.id;
        caret_target.text = data->text;
        caret_target.selectable = true;
        caret_target.user_select = UserSelect::Auto;
        caret_target.caret = state.extent_begin;
        (void)state.controller.press(caret_target);
        SelectionTarget end_target = caret_target;
        end_target.caret = state.extent_end;
        (void)state.controller.drag(end_target);
    } else if (state.extent_begin > 0) {
        // Multi-entry extent starting mid-first-node: the controller range is only the
        // anchor segment's shape for revalidate's liveness read; publish_extent paints the
        // true [begin, size) segment. Park the range at [begin, size) via caret+drag.
        SelectionTarget caret_target;
        caret_target.node = first.id;
        caret_target.text = data->text;
        caret_target.selectable = true;
        caret_target.user_select = UserSelect::Auto;
        caret_target.caret = state.extent_begin;
        (void)state.controller.press(caret_target);
        SelectionTarget end_target = caret_target;
        end_target.caret = data->text.size();
        (void)state.controller.drag(end_target);
    }
}

// The slice-2 single-node drag: resolve the anchor node by id, refuse a gone or
// non-candidate anchor exactly as before, extend through the controller. Only reached for
// same-entry endpoints and no-snapshot gestures, so its behaviour is slice-2's byte for byte.
StaticSelectionRange drag_single_node(BridgeState& state, Node& root, Node& hit, float x, float y) {
    (void)hit;
    const NodeId anchor = state.controller.range().start.node;
    Node* node = find_node_in(root, anchor);
    if (node == nullptr) {
        state.controller.release();
        state.gesture_pointer = 0;
        return plain_here(state.controller.range());
    }
    if (!candidate_here(*node)) {
        state.controller.clear();
        state.gesture_pointer = 0;
        (void)publish_here(*node, SelectionRange{});
        if (state.decorated_id == node->id()) {
            state.decorated_id = 0;
        }
        return {};
    }
    SelectionTarget target = target_for_here(state, *node, x, y);
    const bool changed = state.controller.drag(target);
    if (changed) {
        (void)publish_here(*node, state.controller.range());
        ++state.selection_epoch;
    }
    return plain_here(state.controller.range());
}

// The cross-node drag (issue #1326 slice 3c). The pointer's hit node resolves through
// paint geometry, then the press-time snapshot's by-id table says which entry (if any)
// it is; the endpoint comparison is lexicographic (entry, offset) against the press
// anchor, and the fan-out republishes only on endpoint change.
StaticSelectionRange drag_extent(BridgeState& state, Node& root, std::uint32_t pointer_id, float x,
                                 float y) {
    if (state.gesture_pointer == 0 || pointer_id != state.gesture_pointer) {
        return state.extent_installed ? extent_range_of(state)
                                      : plain_here(state.controller.range());
    }
    // The hit node under the pointer: the deepest TEXT node at the point, so a move
    // over a wrapper box (the block that holds the row, hit because the row's own box
    // is narrower than the point) still resolves to the entry the pointer is over.
    // `hit_test_deep` returns the topmost node whose box holds the point - a parent
    // box can win over its child row when the point is inside the parent but outside
    // the child's 24px-high bounds (slice 3c's rows are 300x24 inside 400x60 blocks).
    Node* hit = root.hit_test_deep(x, y);
    if (hit == nullptr) {
        return state.extent_installed ? extent_range_of(state)
                                      : plain_here(state.controller.range());
    }
    if (hit->element_kind() != ElementKind::Text || !candidate_here(*hit)) {
        // The point landed on a wrapper (or a non-candidate): the drag target is the
        // deepest candidate Text node under the hit whose world bounds hold the
        // point - rows are narrower than their block wrappers, so `hit_test_deep`
        // alone can name the wrapper one level up. A point holding no candidate is
        // an absent target: the gesture keeps its last valid endpoint.
        struct DeepestText {
            Node* found = nullptr;
            float px = 0.0f;
            float py = 0.0f;
            void visit(Node& under) {
                if (under.element_kind() == ElementKind::Text && under.text_selection_allowed() &&
                    under.paint_data() && under.paint_data()->spans().empty()) {
                    const rhi::Rect wb = under.world_bounds();
                    if (px >= wb.x && px < wb.x + wb.width && py >= wb.y && py < wb.y + wb.height) {
                        found = &under;
                    }
                }
                for (auto& child : under.live_children()) {
                    visit(*child);
                }
            }
        };
        DeepestText search;
        search.px = x;
        search.py = y;
        search.visit(*hit);
        if (search.found == nullptr) {
            return state.extent_installed ? extent_range_of(state)
                                          : plain_here(state.controller.range());
        }
        hit = search.found;
    }
    if (!state.have_press_entry || state.scope.empty()) {
        // No snapshot to extend against (capture refused, or the press named no entry):
        // the gesture is single-node only, exactly as slice 2.
        return drag_single_node(state, root, *hit, x, y);
    }
    const auto hit_index = state.scope.index_of(hit->id());
    if (!hit_index.has_value()) {
        return state.extent_installed ? extent_range_of(state)
                                      : plain_here(state.controller.range());
    }
    if (!state.controller.dragging() && !state.extent_installed) {
        return plain_here(state.controller.range());
    }
    // The endpoint in snapshot coordinates.
    const std::uint32_t drag_entry = *hit_index;
    std::size_t drag_offset = 0;
    {
        const std::string* hit_text = text_of_local(*hit);
        if (hit_text == nullptr) {
            return state.extent_installed ? extent_range_of(state)
                                          : plain_here(state.controller.range());
        }
        SelectionTarget drag_target = target_for_here(state, *hit, x, y);
        drag_offset = drag_target.caret.has_value() ? std::min(*drag_target.caret, hit_text->size())
                                                    : drag_target.caret.value_or(0);
        if (!drag_target.caret.has_value()) {
            // No painted caret resolved: keep the last valid endpoint rather than
            // inventing an offset the geometry never produced.
            return state.extent_installed ? extent_range_of(state)
                                          : plain_here(state.controller.range());
        }
    }

    // Lexicographic endpoint order (entry index, byte offset) against the press anchor:
    // dragging backwards across the anchor normalizes instead of inverting the range.
    const std::uint32_t anchor_entry =
        state.extent_installed ? (drag_entry < state.press_entry ? drag_entry : state.press_entry)
                               : state.press_entry;
    (void)anchor_entry;
    const bool backward = drag_entry < state.press_entry ||
                          (drag_entry == state.press_entry && drag_offset < state.press_offset);
    std::uint32_t new_first = 0;
    std::size_t new_begin = 0;
    std::uint32_t new_last = 0;
    std::size_t new_end = 0;
    if (backward) {
        new_first = drag_entry;
        new_begin = drag_offset;
        new_last = state.press_entry;
        new_end = state.press_offset;
    } else {
        new_first = state.press_entry;
        new_begin = state.press_offset;
        new_last = drag_entry;
        new_end = drag_offset;
    }
    // Same-node drags stay on the slice-2 controller path byte-identically (including
    // word/paragraph expansion anchors): only a genuine cross-entry endpoint installs
    // the extent form.
    if (!state.extent_installed && new_first == new_last) {
        return drag_single_node(state, root, *hit, x, y);
    }
    state.extent_first = new_first;
    state.extent_begin = new_begin;
    state.extent_last = new_last;
    state.extent_end = new_end;
    // Gate the fan-out on endpoint change: unchanged moves cost one binary search for
    // the hit entry and nothing else - never a per-node find per move.

    if (extent_unchanged(state)) {
        return extent_range_of(state);
    }
    // Keep the controller's range on the extents first-entry segment so revalidate,
    // single-node copy fallback and the release path keep reading a live range.
    sync_controller_to_extent(state, root);
    if (!publish_extent(state, root)) {
        return {}; // an endpoint gained spans at publish time: extent dropped (documented)
    }
    state.extent_installed = true;
    state.selection_serial = 0; // an extent carries per-entry serials instead
    ++state.selection_epoch;
    return extent_range_of(state);
}

} // namespace tessera::ui
