// SPDX-License-Identifier: MIT

#include "event_bindings.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/state_batch.hpp"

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
    // The node's computed `direction`, which the style sync keeps in its scrollbar look.
    const bool rtl = node.scrollbar_look().rtl;
    rendering::rhi::Mat3 inverse;
    const bool mapped =
        carries_pointer_position(event.type) && node.world_transform().try_inverse(inverse);
    if (!mapped && !rtl) {
        node.run_event_bindings(event, capture);
        return;
    }
    Event local = event;
    local.rtl = rtl;
    if (mapped) {
        inverse.transform_point(event.x, event.y, local.x, local.y);
        const rendering::rhi::Rect& bounds = node.bounds();
        local.box_width = bounds.width;
        local.box_height = bounds.height;
    }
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

namespace {

// The event types whose generated bindings run on every node of the bubble path, like the web's
// bubbling events. The raw pointer events bubble so a handler on a track or a handle hears a press
// on the children drawn inside it. The hover boundary events and the text/IME family keep
// target-only bindings.
bool bindings_bubble(EventType type) {
    switch (type) {
    case EventType::PointerDown:
    case EventType::PointerMove:
    case EventType::PointerUp:
    case EventType::PointerCancel:
    case EventType::KeyDown:
    case EventType::KeyUp:
    case EventType::Click:
    case EventType::DoubleClick:
    case EventType::Wheel:
    case EventType::LongPress:
    case EventType::ContextMenu:
    case EventType::Focus:
    case EventType::Blur:
    case EventType::Tap:
    case EventType::DoubleTap:
    case EventType::Drag:
    case EventType::Swipe:
    case EventType::Pinch:
    case EventType::Rotate:
        return true;
    default:
        return is_animation_event(type);
    }
}

// Capture, target and bubble, until a handler stops the event.
void propagate(std::span<Node* const> path, Event& event) {
    // All handlers of one event read the state of the last render, as in React; what they set
    // commits when the last one returned, before the default action.
    const StateBatch batch;
    Node& target = *path.back();
    event.phase = EventPhase::Capture;
    for (std::size_t i = 0; i + 1 < path.size(); ++i) {
        path[i]->on_event(event);
        if (event.stopped) {
            return;
        }
        // Issue #1861: a generated capture-phase binding (`onDragCapture`, ...) runs on the
        // capture pass after the node's own listener, so an ancestor can claim the gesture with
        // stop_propagation() before the target or its own bubble handlers see it.
        run_bindings_in_node_space(*path[i], event, true);
        if (event.stopped) {
            return;
        }
    }

    event.phase = EventPhase::Target;
    // Capture bindings on the target run before its target listener (and its bubble bindings),
    // matching the DOM order at the target.
    run_bindings_in_node_space(target, event, true);
    if (event.stopped) {
        return;
    }
    target.on_event(event);
    if (event.stopped) {
        return;
    }
    // Generated bindings run after the node's own listeners and before bubbling. They receive a
    // read-only copy, so they cannot consume the event (docs/design/scene-graph.md section 6); the
    // single exception is stop_propagation(), which a binding may request (ADR-100).
    run_bindings_in_node_space(target, event);
    if (event.stopped) {
        return;
    }

    event.phase = EventPhase::Bubble;
    for (std::size_t i = path.size(); i-- > 1;) {
        path[i - 1]->on_event(event);
        if (event.stopped) {
            break;
        }
        // `onClick` on a Button must fire when the pressed node is its label, and `onKeyDown` on a
        // container when a descendant holds focus.
        if (bindings_bubble(event.type)) {
            run_bindings_in_node_space(*path[i - 1], event);
            if (event.stopped) {
                break;
            }
        }
    }
}

} // namespace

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
    propagate(std::span<Node* const>(storage, depth), event);
    // The target's own default action (a text field's editing command) runs after every handler,
    // as in a browser: `preventDefault` skips it, `stopPropagation` does not.
    if (!event.prevent_default) {
        target.run_default_actions(event);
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
