// SPDX-License-Identifier: MIT

// Built-in pinch zoom (part of the InputPump gesture pipeline, issue #1861): a Pinch claim whose
// press target sits in a zoomable scroll container scales the content about the pinch midpoint.
// The scene gesture dispatch has already run, so `gesture_blocked_` carries a handler's
// prevent_default and the `touch-action` chain is checked here exactly as delivery does.

#include "gesture_internal.hpp"
#include "tessera/ui/input_pump.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scroll_zoom.hpp"

#include <cmath>
#include <cstddef>

namespace tessera::ui {
namespace {

// The innermost zoomable ancestor of the press target (the target included). Zoom applies to the
// container that opted in, which may be above a plain scrollable ancestor; resolving by id on every
// event means a removed subtree stops the pinch instead of leaving a dangling pointer.
Node* zoom_target_for_id(Node& root, std::uint64_t target_id) {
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
bool local_point(Node& node, float world_x, float world_y, float& local_x, float& local_y) {
    rhi::Mat3 inverse;
    if (!node.world_transform().try_inverse(inverse)) {
        return false;
    }
    inverse.transform_point(world_x, world_y, local_x, local_y);
    return std::isfinite(local_x) && std::isfinite(local_y);
}

} // namespace

void InputPump::clear_pinch_slots() {
    for (PinchSlot& slot : pinch_slots_) {
        slot = PinchSlot{};
    }
}

void InputPump::apply_gesture_pinch(Node& root) {
    const std::span<const GestureEvent> events = gesture_arena_.events();
    for (std::size_t event_index = 0; event_index < events.size(); ++event_index) {
        const GestureEvent& event = events[event_index];
        if (event.kind != GestureKind::Pinch) {
            continue;
        }
        // Scene dispatch records a handler's prevent_default for the same event index; it also
        // owns the `touch-action` gate for delivery, so the default follows the same rule.
        const bool blocked = event_index < gesture_blocked_.size() && gesture_blocked_[event_index];
        const bool allowed =
            style::touch_action_allows_pinch(detail::effective_touch_action(root, event.target_id));
        PinchSlot* slot = nullptr;
        for (PinchSlot& candidate : pinch_slots_) {
            if (candidate.active && candidate.pointer_id == event.pointer_id) {
                slot = &candidate;
                break;
            }
        }
        switch (event.phase) {
        case GesturePhase::Began: {
            if (slot == nullptr) {
                for (PinchSlot& candidate : pinch_slots_) {
                    if (!candidate.active) {
                        slot = &candidate;
                        break;
                    }
                }
            }
            if (slot == nullptr) {
                continue; // bounded slots exhausted
            }
            slot->pointer_id = event.pointer_id;
            slot->target_id = event.target_id;
            slot->base_scale =
                std::isfinite(event.scale) && event.scale > 0.0f ? event.scale : 1.0f;
            Node* const container = zoom_target_for_id(root, event.target_id);
            slot->start_zoom = container != nullptr ? container->zoom() : 1.0f;
            slot->active = container != nullptr && allowed && !blocked;
            break;
        }
        case GesturePhase::Changed: {
            if (slot == nullptr || !slot->active) {
                break;
            }
            if (blocked || !allowed) {
                slot->active = false;
                break;
            }
            Node* const container = zoom_target_for_id(root, slot->target_id);
            if (container == nullptr) {
                slot->active = false; // the pressed subtree was removed
                break;
            }
            if (!(std::isfinite(event.scale) && event.scale > 0.0f)) {
                break;
            }
            float focus_x = 0.0f;
            float focus_y = 0.0f;
            if (!local_point(*container, event.x, event.y, focus_x, focus_y)) {
                break;
            }
            const float target = slot->start_zoom * (event.scale / slot->base_scale);
            (void)apply_scroll_zoom(*container, target, focus_x, focus_y);
            break;
        }
        case GesturePhase::Ended:
        case GesturePhase::Canceled: {
            // The scale reached so far is kept: a canceled pinch is not a revert. Dropping the slot
            // stops any further move from scaling.
            if (slot != nullptr) {
                slot->pointer_id = 0;
                slot->target_id = 0;
                slot->start_zoom = 1.0f;
                slot->base_scale = 1.0f;
                slot->active = false;
            }
            break;
        }
        }
    }
}

} // namespace tessera::ui
