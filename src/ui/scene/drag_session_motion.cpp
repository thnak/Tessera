// SPDX-License-Identifier: MIT

// What moves during a drag: the source follows the pointer through its transform (the slice has no
// separate overlay drag layer, drag-and-drop-v1.md section 7), and the scroll container under the
// pointer autoscrolls near its edges.

#include "node_lookup.hpp"
#include "tessera/ui/scene/drag_session.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"

#include <algorithm>
#include <iterator>

namespace tessera::ui {
namespace {

bool same(const rendering::rhi::Mat3& a, const rendering::rhi::Mat3& b) {
    return std::equal(std::begin(a.m), std::end(a.m), std::begin(b.m));
}

// The scroll speed along one axis for a pointer at `at` inside [start, start + extent): zero in the
// middle, rising to the maximum at the edge.
float edge_speed(float at, float start, float extent) {
    constexpr float kEdge = DragSession::kAutoscrollEdgePx;
    const float edge = std::min(kEdge, extent * 0.25f);
    if (edge <= 0.0f) {
        return 0.0f;
    }
    const float before = start + edge - at;
    const float after = at - (start + extent - edge);
    const float depth = before > 0.0f ? -before : std::max(after, 0.0f);
    return std::clamp(depth / edge, -1.0f, 1.0f) * DragSession::kAutoscrollMaxSpeed;
}

} // namespace

void DragSession::apply_visual(Node& root) {
    Node* const node = find_node_in(root, source_->node_id);
    if (node == nullptr || node != source_->node) {
        return;
    }
    const rendering::rhi::Rect bounds = node->world_bounds();
    original_ = node->transform();
    applied_ = rendering::rhi::Mat3::translation(x_ - grab_x_ - bounds.x, y_ - grab_y_ - bounds.y) *
               original_;
    node->set_transform(applied_);
    visual_ = true;
    for (Node* at = node; at != nullptr && at != &root; at = at->parent()) {
        raised_.push_back({at->id(), at->z_index()});
        at->set_z_index(kDragZIndex);
    }
}

void DragSession::restore_visual(Node& root) {
    if (!visual_) {
        return;
    }
    visual_ = false;
    for (const Raised& entry : raised_) {
        Node* const node = find_node_in(root, entry.id);
        if (node != nullptr && node->z_index() == kDragZIndex) {
            node->set_z_index(entry.z_index);
        }
    }
    raised_.clear();
    Node* const node = find_node_in(root, source_->node_id);
    // A restyle during the drag may have written a new transform; that one stays.
    if (node != nullptr && same(node->transform(), applied_)) {
        node->set_transform(original_);
    }
}

bool DragSession::step(Node& root, double now_s) {
    if (!files_ && (phase_ != Phase::Dragging || keyboard_)) {
        last_step_s_ = -1.0;
        return false;
    }
    const double elapsed = last_step_s_ < 0.0 ? 1.0 / 60.0 : now_s - last_step_s_;
    const float dt = static_cast<float>(std::clamp(elapsed, 0.0, kAutoscrollMaxStep));
    Node* const hit = hit_id_ != 0 ? find_node_in(root, hit_id_) : nullptr;
    for (Node* at = hit != nullptr ? scroll_target(*hit) : nullptr; at != nullptr;) {
        const rendering::rhi::Rect bounds = at->world_bounds();
        const float vx = at->scrollable_x() ? edge_speed(x_, bounds.x, bounds.width) : 0.0f;
        const float vy = at->scrollable_y() ? edge_speed(y_, bounds.y, bounds.height) : 0.0f;
        if ((vx != 0.0f || vy != 0.0f) && scroll_by(*at, vx * dt, vy * dt)) {
            last_step_s_ = now_s;
            refresh(root);
            return true;
        }
        at = at->parent() != nullptr ? scroll_target(*at->parent()) : nullptr;
    }
    last_step_s_ = -1.0;
    return false;
}

} // namespace tessera::ui
