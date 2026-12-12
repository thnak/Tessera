// SPDX-License-Identifier: MIT
//
// Drag-select autoscroll for static text (issue #1326 tail): while a selection drag is held near
// or past a scroll ancestor's viewport edge, step that ancestor's offset every frame and re-hit
// the moving content so the selection endpoint follows what the user sees. The step is the
// engine's existing `scroll_by` (clamped, one Scroll event, Paint|Render dirt), driven by the
// frame loop's dt, so this adds no timer system and allocates nothing on the drag path.
//
// Nearest wins, one scroller at a time: the drag point resolves its nearest scrollable ancestor
// on every step, and a pointer dragged past the container's outer box keeps scrolling the
// container it last resolved (a removed subtree resolves to null and stops).

#include "node_lookup.hpp"
#include "static_selection_bridge.hpp" // src/app, on this target's private include path
#include "static_selection_drag.hpp"
#include "static_selection_handles.hpp"
#include "static_selection_state.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui {
namespace {

// The edge zone that starts autoscrolling, and the speed at full penetration (logical px/s). The
// rate ramps linearly across the margin and caps at the maximum past it, so a small nudge near
// the edge creeps and a pointer held outside the viewport scrolls briskly - never without bound.
constexpr float kAutoscrollEdgeMargin = 32.0f;
constexpr float kAutoscrollMaxSpeed = 1600.0f;
// A long frame must not teleport the content past the endpoint in one step.
constexpr double kAutoscrollMaxStepSeconds = 0.05;

float edge_speed(float coordinate, float start, float end) {
    if (coordinate < start + kAutoscrollEdgeMargin) {
        const float depth = start + kAutoscrollEdgeMargin - coordinate;
        return -kAutoscrollMaxSpeed * std::min(1.0f, depth / kAutoscrollEdgeMargin);
    }
    if (coordinate > end - kAutoscrollEdgeMargin) {
        const float depth = coordinate - (end - kAutoscrollEdgeMargin);
        return kAutoscrollMaxSpeed * std::min(1.0f, depth / kAutoscrollEdgeMargin);
    }
    return 0.0f;
}

} // namespace

bool step_static_selection_autoscroll(StaticSelectionBridge& bridge, Node& root, double dt) {
    auto* state = static_cast<BridgeState*>(bridge.user);
    if (state == nullptr || !state->drag_active || state->gesture_pointer == 0 || !(dt > 0.0)) {
        return false;
    }
    if (!state->extent_installed && !state->controller.dragging()) {
        return false;
    }
    // The drag point's nearest scroll ancestor this step; a pointer past the scroller's outer box
    // (or outside the scene) falls back to the one the gesture last resolved.
    Node* hit = root.hit_test_deep(state->drag_x, state->drag_y);
    if (Node* const scroller = hit != nullptr ? scroll_target(*hit) : nullptr;
        scroller != nullptr) {
        state->autoscroll_id = scroller->id();
    }
    Node* scroller = scroll_target_for_id(root, state->autoscroll_id);
    if (scroller == nullptr) {
        state->autoscroll_id = 0;
        return false;
    }
    const rhi::Rect box = scroller->world_bounds();
    const float left = box.x + scroller->scrollport_left();
    const float top = box.y + scroller->scrollport_top();
    const float right = left + scrollport_width(*scroller);
    const float bottom = top + scrollport_height(*scroller);
    // Only axes the container can actually move contribute; a non-scrollable axis would clamp its
    // delta to zero anyway, and reading its speed keeps the edge rule one expression.
    const float speed_x = scroller->scrollable_x() ? edge_speed(state->drag_x, left, right) : 0.0f;
    const float speed_y = scroller->scrollable_y() ? edge_speed(state->drag_y, top, bottom) : 0.0f;
    if (speed_x == 0.0f && speed_y == 0.0f) {
        return false;
    }
    const float step = static_cast<float>(std::min(dt, kAutoscrollMaxStepSeconds));
    if (!scroll_by(*scroller, speed_x * step, speed_y * step)) {
        return false; // at the edge's limit: nothing moves, nothing to wake for
    }
    // The endpoint follows the content: hit-test the same pointer point against the offset that
    // just moved, through the one drag path the pointer moves already use.
    if (state->handle_drag != BridgeState::Handle::None) {
        if (state->extent_installed) {
            (void)drag_handle_extent(*state, root, state->drag_x, state->drag_y);
        } else if (Node* const anchor = find_node_in(root, state->controller.range().start.node);
                   anchor != nullptr) {
            (void)drag_single_node(*state, root, *anchor, state->drag_x, state->drag_y);
        }
    } else {
        (void)drag_extent(*state, root, state->gesture_pointer, state->drag_x, state->drag_y);
    }
    return state->drag_active && state->gesture_pointer != 0;
}

} // namespace tessera::ui
