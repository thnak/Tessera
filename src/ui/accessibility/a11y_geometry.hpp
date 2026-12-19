// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>

namespace tessera::ui::a11y::detail {

using rendering::rhi::Rect;

inline bool intersects(const Rect& lhs, const Rect& rhs) {
    const float left = std::max(lhs.x, rhs.x);
    const float top = std::max(lhs.y, rhs.y);
    const float right = std::min(lhs.x + lhs.width, rhs.x + rhs.width);
    const float bottom = std::min(lhs.y + lhs.height, rhs.y + rhs.height);
    return right > left && bottom > top;
}

inline Rect intersect(const Rect& lhs, const Rect& rhs) {
    const float left = std::max(lhs.x, rhs.x);
    const float top = std::max(lhs.y, rhs.y);
    const float right = std::min(lhs.x + lhs.width, rhs.x + rhs.width);
    const float bottom = std::min(lhs.y + lhs.height, rhs.y + rhs.height);
    return Rect{left, top, std::max(0.0f, right - left), std::max(0.0f, bottom - top)};
}

// The scroll container's visible world box (border box inset by its scrollport insets).
inline Rect scrollport_rect(const Node& node) {
    const Rect box = node.world_bounds();
    return Rect{box.x + node.scrollport_left(), box.y + node.scrollport_top(),
                std::max(0.0f, box.width - node.scrollport_left() - node.scrollport_right()),
                std::max(0.0f, box.height - node.scrollport_top() - node.scrollport_bottom())};
}

inline bool is_scrollable(const Node& node) {
    return node.scrollable_x() || node.scrollable_y();
}

} // namespace tessera::ui::a11y::detail
