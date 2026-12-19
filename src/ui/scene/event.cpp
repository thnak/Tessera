// SPDX-License-Identifier: MIT

#include "event_bindings.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/node.hpp"

#include <array>
#include <cstddef>
#include <span>
#include <vector>

namespace tessera::ui {

namespace {

// Typical scene depth fits the inline buffer, so an event never allocates; only a tree deeper than
// this takes one allocation for the whole dispatch (hot-path rule, issue #286 performance gate).
constexpr std::size_t kInlinePathDepth = 64;

bool carries_pointer_position(EventType type) {
    switch (type) {
    case EventType::PointerDown:
    case EventType::PointerUp:
    case EventType::PointerMove:
    case EventType::PointerOver:
    case EventType::PointerOut:
    case EventType::PointerEnter:
    case EventType::PointerLeave:
    case EventType::Click:
    case EventType::DoubleClick:
    case EventType::LongPress:
    case EventType::ContextMenu:
    case EventType::PointerCancel:
    case EventType::Tap:
    case EventType::DoubleTap:
    case EventType::Drag:
    case EventType::Swipe:
    case EventType::Pinch:
    case EventType::Rotate:
        return true;
    default:
        return false;
    }
}

} // namespace

// Generated bindings read `x`/`y` as node-local logical px (jsx-intrinsics-v1 common-and-events
// section 2), so a handler can turn a pointer position into a fraction of its own box (a slider
// track). Dispatch carries scene coordinates, which `Node::on_event` listeners keep; only the
// read-only copy a binding receives is mapped into the bound node's box space, through the same
// inverse world transform hit testing uses. The copy also carries the bound node's border-box
// extent (`box_width`/`box_height`, issue #1729) -- the denominator of that same box space -- so
// `e.x / e.width` is a fraction with no state round trip. A node without bindings pays nothing,
// and a singular transform leaves the scene position (nothing meaningful to map to).
void run_bindings_in_node_space(const Node& node, const Event& event, bool capture) {
    if (node.event_bindings().empty()) {
        return;
    }
    rendering::rhi::Mat3 inverse;
    if (!carries_pointer_position(event.type) || !node.world_transform().try_inverse(inverse)) {
        node.run_event_bindings(event, capture);
        return;
    }
    Event local = event;
    inverse.transform_point(event.x, event.y, local.x, local.y);
    const rendering::rhi::Rect& bounds = node.bounds();
    local.box_width = bounds.width;
    local.box_height = bounds.height;
    node.run_event_bindings(local, capture);
    // The requests a binding may make on its read-only copy (ADR-100, #1327) are carried back from
    // the node-space copy: end propagation (the gesture capture claim) and suppress the default.
    if (local.stopped) {
        event.stop_propagation();
    }
    if (local.prevent_default) {
        event.prevent_default = true;
    }
}

bool dispatch_event_to(Node& target, Event& event) {
    std::size_t depth = 0;
    for (const Node* node = &target; node != nullptr; node = node->parent()) {
        ++depth;
    }
    std::array<Node*, kInlinePathDepth> inline_path;
    std::vector<Node*> heap_path;
    Node** storage = inline_path.data();
    if (depth > kInlinePathDepth) {
        heap_path.resize(depth);
        storage = heap_path.data();
    }
    // Root first: the capture phase walks it forward, the bubble phase backward.
    std::size_t slot = depth;
    for (Node* node = &target; node != nullptr; node = node->parent()) {
        storage[--slot] = node;
    }
    const std::span<Node*> path(storage, depth);

    event.phase = EventPhase::Capture;
    for (std::size_t i = 0; i + 1 < path.size(); ++i) {
        path[i]->on_event(event);
        if (event.stopped) {
            return true;
        }
        // Issue #1861: a generated capture-phase binding (`onDragCapture`, ...) runs on the
        // capture pass after the node's own listener, so an ancestor can claim the gesture with
        // stop_propagation() before the target or its own bubble handlers see it.
        run_bindings_in_node_space(*path[i], event, true);
        if (event.stopped) {
            return true;
        }
    }

    event.phase = EventPhase::Target;
    // Capture bindings on the target run before its target listener (and its bubble bindings),
    // matching the DOM order at the target.
    run_bindings_in_node_space(target, event, true);
    if (event.stopped) {
        return true;
    }
    target.on_event(event);
    if (event.stopped) {
        return true;
    }
    // Generated bindings run after the node's own listeners and before bubbling. They receive a
    // read-only copy, so they cannot consume the event (docs/design/scene-graph.md section 6); the
    // single exception is stop_propagation(), which a binding may request (ADR-100).
    run_bindings_in_node_space(target, event);
    if (event.stopped) {
        return true;
    }

    event.phase = EventPhase::Bubble;
    for (std::size_t i = path.size(); i-- > 1;) {
        path[i - 1]->on_event(event);
        if (event.stopped) {
            break;
        }
        // Click bubbles through generated bindings too: `onClick` on a Button must fire when the
        // pressed node is its label. So do the animation and transition events, which bubble like
        // the web's; the wheel, the long press (issue #1328) and the context-menu request (issue
        // #1327) bubble the same way, so an ancestor's handler fires over a descendant. Other
        // event types keep target-only bindings.
        if (event.type == EventType::Click || event.type == EventType::DoubleClick ||
            event.type == EventType::Wheel || event.type == EventType::LongPress ||
            event.type == EventType::ContextMenu || event.type == EventType::Focus ||
            event.type == EventType::Blur || event.type == EventType::Tap ||
            event.type == EventType::DoubleTap || event.type == EventType::Drag ||
            event.type == EventType::Swipe || event.type == EventType::Pinch ||
            event.type == EventType::Rotate || is_animation_event(event.type)) {
            run_bindings_in_node_space(*path[i - 1], event);
            if (event.stopped) {
                break;
            }
        }
    }

    return true;
}

bool dispatch_event(Node& root, Event& event) {
    Node* target = root.hit_test_deep(event.x, event.y);
    if (target == nullptr) {
        return false;
    }
    return dispatch_event_to(*target, event);
}

} // namespace tessera::ui
