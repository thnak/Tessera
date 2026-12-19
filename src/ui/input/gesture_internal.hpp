// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/style/layout/touch_action.hpp"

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

} // namespace tessera::ui::detail
