// SPDX-License-Identifier: MIT
//
// Touch selection handles for static text (issue #1326 tail, G-02). The grab dots paint from the
// decoration (paint_text_decoration.cpp); this TU resolves the same geometry for hit testing and
// turns a handle press into the existing controller/extent gesture with the stationary endpoint
// as its anchor, so a handle drag moves exactly one endpoint and reuses every drag rule already
// tested for pointer selections.

#include "node_lookup.hpp"
#include "static_selection_drag.hpp"
#include "static_selection_extent.hpp"
#include "static_selection_handles.hpp"
#include "static_selection_scope.hpp"
#include "tessera/ui/paint/text_field_geometry.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/text/selection_controller.hpp"

#include <algorithm>
#include <optional>

namespace tessera::ui {
namespace {

using text::SelectionRange;
using text::SelectionTarget;

const std::string* text_of(const Node& node) {
    const std::optional<PaintData>& data = node.paint_data();
    if (!data.has_value() || data->kind != PaintKind::Text) {
        return nullptr;
    }
    return &data->text;
}

style::ComputedStyle style_of(const BridgeState& state, const Node& node) {
    paint::StyleProvider* const styles = styles_of(state);
    return styles != nullptr ? styles->resolve(node) : style::ComputedStyle{};
}

// A controller target at a byte offset instead of a point: the handle drag's anchor and its
// current endpoint come from the settled range, so no hit test may move them.
SelectionTarget target_at_offset(const BridgeState& state, const Node& node, std::size_t offset) {
    SelectionTarget target;
    target.node = node.id();
    const std::string* text = text_of(node);
    target.text = text != nullptr ? std::string_view(*text) : std::string_view{};
    target.selectable = node.text_selection_allowed();
    target.user_select = node.user_select();
    target.caret = std::min(offset, target.text.size());
    target.style = text::text_style_from(style_of(state, node), font_feature_values_of(state));
    if (const std::optional<PaintData>& data = node.paint_data(); data.has_value()) {
        target.constraints.wrap = data->wrap == PaintWrap::Wrap;
    }
    target.constraints.max_width = std::max(0.0f, node.world_bounds().width);
    if (const paint::PaintTextMetricsSource* const metrics = metrics_of(state);
        metrics != nullptr) {
        target.metrics = metrics->metrics(target.style);
    }
    return target;
}

// The grab dot's box in world coordinates, through the same caret geometry paint draws with.
bool handle_box(const BridgeState& state, Node& node, std::size_t offset, rhi::Rect& out) {
    const std::optional<paint::CaretBox> caret =
        paint::text_field_caret_box(node, style_of(state, node), node.world_bounds(), offset,
                                    metrics_of(state), 1.0f, font_feature_values_of(state));
    if (!caret.has_value()) {
        return false;
    }
    const paint::CaretBox dot = paint::selection_handle_box(*caret);
    out = rhi::Rect{dot.x, dot.y, dot.width, dot.height};
    return true;
}

float distance_sq(const rhi::Rect& box, float x, float y) {
    const float dx = x - (box.x + box.width * 0.5f);
    const float dy = y - (box.y + box.height * 0.5f);
    return dx * dx + dy * dy;
}

// The caret nearest the pointer in `node`, through the painted content box. A point below the
// text (where a handle sits) clamps to the nearest line, which is what lets a handle drag follow
// the finger's x without requiring it to stay inside the glyph box.
std::optional<std::size_t> caret_at_point(const BridgeState& state, const Node& node, float x,
                                          float y) {
    const std::optional<text::TextHit> hit =
        paint::text_node_hit(node, style_of(state, node), node.world_bounds(), x, y,
                             metrics_of(state), font_feature_values_of(state));
    if (!hit.has_value()) {
        return std::nullopt;
    }
    return hit->byte_offset;
}

StaticSelectionRange current_range(const BridgeState& state) {
    if (state.extent_installed) {
        return extent_range_of(state);
    }
    const SelectionRange& range = state.controller.range();
    if (!range.is_readable()) {
        return {};
    }
    return StaticSelectionRange{range.start.node, range.start.offset, range.end.offset};
}

} // namespace

SelectionHandleAnchor selection_handle_anchor(const BridgeState& state, Node& root, bool start) {
    SelectionHandleAnchor anchor;
    anchor.extent = state.extent_installed;
    if (state.extent_installed) {
        if (state.scope.entries.empty() || state.extent_first > state.extent_last ||
            state.extent_last >= state.scope.entries.size()) {
            return anchor;
        }
        const std::uint32_t index = start ? state.extent_first : state.extent_last;
        const ScopeEntry& entry = state.scope.entries[index];
        Node* node = find_node_in(root, entry.id);
        if (node == nullptr || node->serial() != entry.serial || text_of(*node) == nullptr) {
            return anchor;
        }
        anchor.valid = true;
        anchor.node = node->id();
        anchor.offset = start ? state.extent_begin : state.extent_end;
        anchor.entry = index;
        return anchor;
    }
    const SelectionRange& range = state.controller.range();
    if (!range.is_readable()) {
        return anchor;
    }
    Node* node = find_node_in(root, range.start.node);
    if (node == nullptr || text_of(*node) == nullptr) {
        return anchor;
    }
    anchor.valid = true;
    anchor.node = node->id();
    anchor.offset = start ? range.start.offset : range.end.offset;
    return anchor;
}

bool hit_selection_handle(const BridgeState& state, Node& root, float x, float y,
                          BridgeState::Handle& out) {
    float best_distance = paint::kSelectionHandleTouchRadius * paint::kSelectionHandleTouchRadius;
    bool found = false;
    for (const bool start : {true, false}) {
        const SelectionHandleAnchor anchor = selection_handle_anchor(state, root, start);
        if (!anchor.valid) {
            continue;
        }
        Node* node = find_node_in(root, anchor.node);
        if (node == nullptr) {
            continue;
        }
        rhi::Rect box;
        if (!handle_box(state, *node, anchor.offset, box)) {
            continue;
        }
        const float distance = distance_sq(box, x, y);
        if (distance <= best_distance) {
            best_distance = distance;
            out = start ? BridgeState::Handle::Start : BridgeState::Handle::End;
            found = true;
        }
    }
    return found;
}

StaticSelectionRange begin_handle_drag(BridgeState& state, Node& root, std::uint32_t pointer_id,
                                       BridgeState::Handle handle) {
    if (handle == BridgeState::Handle::None) {
        return current_range(state);
    }
    const bool moving_start = handle == BridgeState::Handle::Start;
    const SelectionHandleAnchor moving = selection_handle_anchor(state, root, moving_start);
    const SelectionHandleAnchor stationary = selection_handle_anchor(state, root, !moving_start);
    if (!moving.valid || !stationary.valid) {
        state.handle_drag = BridgeState::Handle::None;
        return current_range(state);
    }
    state.handle_drag = handle;
    state.gesture_pointer = pointer_id;
    state.gesture_live = true;
    state.drag_active = true;
    state.drag_x = 0.0f;
    state.drag_y = 0.0f;

    if (state.extent_installed) {
        // A cross-node extent reuses the press-anchor slot: the stationary endpoint is the
        // anchor the extent drag normalizes against, so only the grabbed end can move.
        state.press_entry = stationary.entry;
        state.press_offset = stationary.offset;
        state.have_press_entry = true;
        return extent_range_of(state);
    }
    Node* node = find_node_in(root, moving.node);
    if (node == nullptr) {
        state.handle_drag = BridgeState::Handle::None;
        return current_range(state);
    }
    // Single node: press at the stationary end, then drag to the grabbed end, which reproduces
    // the settled range with the anchor on the right side.
    SelectionTarget press = target_at_offset(state, *node, stationary.offset);
    (void)state.controller.press(press);
    SelectionTarget extend = target_at_offset(state, *node, moving.offset);
    (void)state.controller.drag(extend);
    return current_range(state);
}

StaticSelectionRange drag_handle_extent(BridgeState& state, Node& root, float x, float y) {
    if (state.handle_drag == BridgeState::Handle::None || !state.extent_installed ||
        state.scope.entries.empty()) {
        return current_range(state);
    }
    const bool start = state.handle_drag == BridgeState::Handle::Start;
    const std::uint32_t index = start ? state.extent_first : state.extent_last;
    if (index >= state.scope.entries.size()) {
        return current_range(state);
    }
    const ScopeEntry& entry = state.scope.entries[index];
    Node* node = find_node_in(root, entry.id);
    if (node == nullptr || node->serial() != entry.serial || text_of(*node) == nullptr) {
        return current_range(state);
    }
    const std::optional<std::size_t> caret = caret_at_point(state, *node, x, y);
    if (!caret.has_value()) {
        return current_range(state);
    }
    if (start) {
        state.extent_begin = *caret;
    } else {
        state.extent_end = *caret;
    }
    // A one-entry extent has both handles on the same node: dragging one past the other swaps
    // them, exactly as a normal backwards drag normalizes its endpoint order.
    if (state.extent_first == state.extent_last && state.extent_begin > state.extent_end) {
        std::swap(state.extent_begin, state.extent_end);
    }
    sync_controller_to_extent(state, root);
    if (!publish_extent(state, root)) {
        return {};
    }
    ++state.selection_epoch;
    return extent_range_of(state);
}

} // namespace tessera::ui
