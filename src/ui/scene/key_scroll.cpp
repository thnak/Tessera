// SPDX-License-Identifier: MIT
//
// Keyboard scrolling (include/tessera/ui/scene/key_scroll.hpp). The same chain rule as the wheel:
// the innermost container that can move on the axis takes the step, an exhausted one hands it on
// only while its `overscroll-behavior` chains.

#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/key_scroll.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"

namespace tessera::ui {
namespace {

enum class Axis : unsigned char { Vertical, Horizontal };

bool scrolls_on(const Node& node, Axis axis) {
    return axis == Axis::Vertical ? node.scrollable_y() && max_scroll_y(node) > 0.0f
                                  : node.scrollable_x() && max_scroll_x(node) > 0.0f;
}

// The nearest ancestor-or-self that scrolls on `axis`; the page size is measured on it.
Node* container_for(Node& start, Axis axis) {
    for (Node* node = &start; node != nullptr; node = node->parent()) {
        if (scrolls_on(*node, axis)) {
            return node;
        }
    }
    return nullptr;
}

} // namespace

bool is_scroll_key(KeyCode key, Modifier modifiers) {
    // Ctrl/Alt/Meta/Shift combinations belong to the app and the platform; the lock states
    // (Caps Lock, Num Lock) are not chords.
    constexpr Modifier kChord =
        Modifier::Shift | Modifier::Control | Modifier::Alt | Modifier::Meta;
    if (has_modifier(modifiers, kChord)) {
        return false;
    }
    switch (key) {
    case key::kArrowUp:
    case key::kArrowDown:
    case key::kArrowLeft:
    case key::kArrowRight:
    case key::kPageUp:
    case key::kPageDown:
    case key::kHome:
    case key::kEnd:
        return true;
    default:
        return false;
    }
}

bool apply_key_scroll(Node& start, KeyCode key, bool smooth, bool reduced_motion) {
    float wheel_x = 0.0f; // in wheel units, like the wheel's own deltas
    float wheel_y = 0.0f;
    constexpr float kArrow = kKeyScrollStep / kPixelsPerWheelUnit;
    switch (key) {
    case key::kArrowDown:
        wheel_y = kArrow;
        break;
    case key::kArrowUp:
        wheel_y = -kArrow;
        break;
    case key::kArrowRight:
        wheel_x = kArrow;
        break;
    case key::kArrowLeft:
        wheel_x = -kArrow;
        break;
    case key::kPageDown:
    case key::kPageUp: {
        const Node* const container = container_for(start, Axis::Vertical);
        if (container == nullptr) {
            return false;
        }
        const float page = scrollport_height(*container) * 0.9f / kPixelsPerWheelUnit;
        wheel_y = key == key::kPageDown ? page : -page;
        break;
    }
    case key::kHome:
    case key::kEnd: {
        // To the edge, immediately: the container is the nearest one that can still move that way.
        const bool end = key == key::kEnd;
        for (Node* node = &start; node != nullptr; node = node->parent()) {
            if (!scrolls_on(*node, Axis::Vertical)) {
                continue;
            }
            const float target = end ? max_scroll_y(*node) : 0.0f;
            node->clear_scroll_animation();
            if (scroll_to(*node, node->scroll_x(), target)) {
                return true;
            }
            if (!allow_chain(*node)) {
                return false;
            }
        }
        return false;
    }
    default:
        return false;
    }
    return smooth ? apply_wheel_scroll_smooth(start, wheel_x, wheel_y, reduced_motion)
                  : apply_wheel_scroll(start, wheel_x, wheel_y);
}

} // namespace tessera::ui
