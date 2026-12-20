// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/style/layout/touch_action.hpp"

#include <cmath>
#include <cstdint>

// Internal shared helpers of the InputPump gesture pipeline (issue #1861), split from
// input_pump.cpp so both the scene dispatch (input_pump.cpp) and the pan default (gesture_pan.cpp)
// compute the same effective `touch-action` chain without duplicating it.
namespace tessera::ui::detail {

// The spec's effective touch-action of the gesture target: the intersection of every node's own
// mask from the deepest hit node up to the root. Not inherited, so a descendant keeps its value
// while an ancestor's restriction still applies. A missing id resolves to `auto` (unrestricted).
inline style::TouchAction effective_touch_action(Node& root, std::uint64_t target_id) {
    style::TouchAction mask = style::kTouchActionAuto;
    for (Node* node = find_node_by_id(root, static_cast<NodeId>(target_id)); node != nullptr;
         node = node->parent()) {
        mask = mask & node->touch_action();
    }
    return mask;
}

// The innermost zoomable ancestor of the press target (the target included). Built-in zoom applies
// to the container that opted in, which may be above a plain scrollable ancestor; resolving by id
// on every event means a removed subtree stops the gesture instead of leaving a dangling pointer.
inline Node* zoom_target_for_id(Node& root, std::uint64_t target_id) {
    Node* node = find_node_by_id(root, static_cast<NodeId>(target_id));
    for (; node != nullptr; node = node->parent()) {
        if (node->zoomable()) {
            return node;
        }
    }
    return nullptr;
}

// The gesture point in `node`'s box space (the space the scroll model uses). World transforms
// already include every ancestor scroll and zoom.
inline bool local_point(Node& node, float world_x, float world_y, float& local_x, float& local_y) {
    rhi::Mat3 inverse;
    if (!node.world_transform().try_inverse(inverse)) {
        return false;
    }
    inverse.transform_point(world_x, world_y, local_x, local_y);
    return std::isfinite(local_x) && std::isfinite(local_y);
}

} // namespace tessera::ui::detail
