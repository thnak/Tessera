// SPDX-License-Identifier: MIT
//
// Smooth programmatic scrolling (`scroll-behavior: smooth`, docs/specs/scroll-and-gestures-v1.md
// section 2), and notched wheel smoothing (interaction-defaults-v1 section 7.2). A request stores
// a clamped target; each fixed step moves the offset by a deterministic exponential approach (two
// chained ones for a wheel move) and the final sub-epsilon step snaps. Allocation-free,
// UI-thread only, no wall clock: the frame loop passes the tick duration, so the same dt sequence
// always produces the same offsets.

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scroll_snap.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace tessera::ui {
namespace {

float finite(float value) {
    return std::isfinite(value) ? value : 0.0f;
}

float clamped_x(const Node& node, float x) {
    return std::clamp(finite(x), 0.0f, max_scroll_x(node));
}

float clamped_y(const Node& node, float y) {
    return std::clamp(finite(y), 0.0f, max_scroll_y(node));
}

} // namespace

bool scroll_to_programmatic(Node& node, float x, float y, bool reduced_motion) {
    const float target_x = clamped_x(node, x);
    const float target_y = clamped_y(node, y);
    // Reduced motion makes every smooth request immediate (docs/specs/accessibility-v1.md).
    const bool smooth = node.scroll_behavior() == ScrollBehavior::Smooth && !reduced_motion;
    if (!smooth) {
        node.clear_scroll_animation();
        return scroll_to(node, target_x, target_y);
    }
    if (target_x == node.scroll_x() && target_y == node.scroll_y()) {
        // Requesting the current offset cancels an in-flight animation instead of starting a no-op.
        node.clear_scroll_animation();
        return false;
    }
    node.set_scroll_animation_target(target_x, target_y);
    return true;
}

bool scroll_by_programmatic(Node& node, float dx, float dy, bool reduced_motion) {
    return scroll_to_programmatic(node, node.scroll_x() + finite(dx), node.scroll_y() + finite(dy),
                                  reduced_motion);
}

bool advance_scroll_animation(Node& node, double dt, bool reduced_motion) {
    if (!node.scroll_animation_active()) {
        return false;
    }
    // Content/viewport changes since the request can lower the maximum offset; re-clamp the target
    // before stepping so the invariant (offset <= max) always holds.
    const float target_x = clamped_x(node, node.scroll_animation_target_x());
    const float target_y = clamped_y(node, node.scroll_animation_target_y());
    // A bounded move is a wheel notch (a keyboard step travels the same path); its end is the end
    // of the gesture, which is when CSS Scroll Snap applies (section 4).
    const bool wheel_step = node.scroll_animation_budget() > 0.0f;
    if (reduced_motion) {
        node.clear_scroll_animation();
        (void)scroll_to(node, target_x, target_y);
        const bool snap_started = wheel_step && scroll_snap::settle_directional(node);
        return snap_started; // a started snap move is still to be stepped (and will be jumped)
    }
    if (!std::isfinite(dt) || dt <= 0.0) {
        return true;
    }
    // A bounded move (a wheel move) spends its budget each step and snaps when it runs out, so the
    // move ends within the cap whatever the distance; an unbounded one (budget 0) only settles.
    const float budget = node.scroll_animation_budget();
    const bool bounded = budget > 0.0f;
    const float budget_left = budget - static_cast<float>(dt);
    node.set_scroll_animation_target(target_x, target_y, bounded ? budget_left : 0.0f);
    float next_x = 0.0f;
    float next_y = 0.0f;
    float lead_x = target_x;
    float lead_y = target_y;
    if (bounded) {
        // The exact solution over dt of lead' = (target - lead) / tau and
        // offset' = (lead - offset) / tau, so the result does not depend on the step size.
        const float ratio = static_cast<float>(dt) / kWheelSmoothTimeConstant;
        const float factor = std::exp(-ratio);
        const float gap_x = node.scroll_animation_lead_x() - target_x;
        const float gap_y = node.scroll_animation_lead_y() - target_y;
        lead_x = target_x + gap_x * factor;
        lead_y = target_y + gap_y * factor;
        next_x = target_x + (node.scroll_x() - target_x + gap_x * ratio) * factor;
        next_y = target_y + (node.scroll_y() - target_y + gap_y * ratio) * factor;
        node.set_scroll_animation_lead(lead_x, lead_y);
    } else {
        const float factor = std::exp(-static_cast<float>(dt) / kSmoothScrollTimeConstant);
        next_x = target_x + (node.scroll_x() - target_x) * factor;
        next_y = target_y + (node.scroll_y() - target_y) * factor;
    }
    // The lead has to have arrived too: after a reversal the offset can cross the target while the
    // lead is still behind it.
    const auto arrived = [](float target, float value) {
        return std::abs(target - value) <= kSmoothScrollEpsilon;
    };
    const bool settled = (bounded && budget_left <= 0.0f) ||
                         (arrived(target_x, next_x) && arrived(target_y, next_y) &&
                          arrived(target_x, lead_x) && arrived(target_y, lead_y));
    if (settled) {
        next_x = target_x;
        next_y = target_y;
        node.clear_scroll_animation();
    }
    // scroll_to clamps again and emits exactly one Scroll event for the applied move.
    (void)scroll_to(node, next_x, next_y);
    const bool snap_started = settled && wheel_step && scroll_snap::settle_directional(node);
    // A settle that started a new snap move is still animating.
    return !settled || snap_started;
}

bool is_notch_wheel(float wheel_x, float wheel_y) {
    const auto whole = [](float value) {
        return std::isfinite(value) && value == std::trunc(value);
    };
    return (wheel_x != 0.0f || wheel_y != 0.0f) && whole(wheel_x) && whole(wheel_y);
}

bool apply_wheel_scroll_smooth(Node& target, float wheel_x, float wheel_y, bool reduced_motion) {
    Node* container = scroll_target(target);
    if (container == nullptr) {
        return false;
    }
    float dx = finite(wheel_x) * kPixelsPerWheelUnit;
    float dy = finite(wheel_y) * kPixelsPerWheelUnit;
    bool changed = false;
    while (container != nullptr) {
        // Measure against where the container is heading, so a second notch during a move extends
        // the target instead of restarting from the current offset.
        const bool moving = container->scroll_animation_active();
        const float base_x =
            moving ? container->scroll_animation_target_x() : container->scroll_x();
        const float base_y =
            moving ? container->scroll_animation_target_y() : container->scroll_y();
        const float next_x = clamped_x(*container, base_x + dx);
        const float next_y = clamped_y(*container, base_y + dy);
        const float consumed_x = next_x - base_x;
        const float consumed_y = next_y - base_y;
        if (consumed_x != 0.0f || consumed_y != 0.0f) {
            if (!moving) {
                // A step from rest starts a new gesture; drop an interrupted one's leftover record.
                scroll_snap::forget_gesture(*container);
            }
            // Remember the direction and size of the step: when the gesture settles, the snap
            // target is the next position in that direction, not the nearest in absolute distance.
            scroll_snap::note_gesture_step(*container, consumed_x, consumed_y, base_x, base_y);
            if (reduced_motion) {
                container->clear_scroll_animation();
                changed = scroll_to(*container, next_x, next_y) || changed;
                (void)scroll_snap::settle_directional(*container);
            } else {
                container->set_scroll_animation_target(next_x, next_y, kWheelSmoothCap);
                changed = true;
            }
        }
        dx -= consumed_x;
        dy -= consumed_y;
        if (!allow_chain(*container) || (dx == 0.0f && dy == 0.0f)) {
            break;
        }
        Node* const parent = container->parent();
        container = parent == nullptr ? nullptr : scroll_target(*parent);
    }
    return changed;
}

std::size_t advance_scroll_animations(std::span<Node* const> nodes, double dt,
                                      bool reduced_motion) {
    std::size_t animating = 0;
    for (Node* node : nodes) {
        animating += advance_scroll_animation(*node, dt, reduced_motion) ? 1 : 0;
    }
    return animating;
}

std::size_t advance_scroll_animations(Node& root, double dt, bool reduced_motion) {
    std::size_t animating = advance_scroll_animation(root, dt, reduced_motion) ? 1 : 0;
    for (const auto& child : root.children()) {
        animating += advance_scroll_animations(*child, dt, reduced_motion);
    }
    return animating;
}

} // namespace tessera::ui
