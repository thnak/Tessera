// SPDX-License-Identifier: MIT
//
// Input forwarding for ElementSceneHost (issue #1432 slice 3, spec section 8): the
// surface-facing half of the bridge, split from element_scene_host.cpp at the file-size limit
// and mirroring `ui::canvas::canvas_forward_pointer`. At registration the bridge installs
// scene bindings for the manifest's declared `input` kinds (the priority table below); each
// thunk maps the node-space scene event a generated binding receives into an `ElementEvent`
// (normalized input rebuilt from the scene event, element-local coordinates, `hit_test_part`
// refinement, the entry's last-update frame), drives `ElementHost::dispatch_event`, folds the
// `EventResult` back onto the event copy's mutable fields (`stopped`, `prevent_default` - the
// codegen adapter pattern of ADR-100/#1327), applies the recorder's capture/focus requests to
// the borrowed `InputRouter` (queued on the entry when no router is installed), and delivers
// schema-validated custom events to the host-installed sink. The binding context is a heap
// token per entry, identity-stable across entry-vector growth; every teardown route removes
// exactly the installed contexts, and detaches requested mid-thunk (a sink detaching its own
// node) defer to the outermost thunk's return so no context is freed under its loop. The
// node's binding table is shared with user/generated bindings under one cap: a failed install
// degrades that priority row only.

#include "tessera/element/scene/element_scene_host.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/selector/pseudo_state.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace tessera::element {
namespace {

// The forwarding table (spec section 8): one row per scene event type the element can
// receive, in install-priority order. The binding table filters by exact event type (the
// CanvasHost precedent binds Down/Move/Up/Cancel separately), and the node's shared
// `kMaxEventBindings` cap is eight - so an element declaring more rows loses the tail: the
// pointer stream comes first (the primary contract), then wheel, pinch and rotate (issue #1861),
// key-down, text, and key-up last (the first row starved under cap pressure). Composition/EditText
// install no row in slice 3 (named limitation, spec §8): they share the Text kind's focus gate and
// normalized rebuild, so a later slice adds them without new machinery. Gamepad declares no row:
// the normalized input vocabulary has no gamepad event yet (named limitation, spec §8).
struct ForwardedRow {
    ui::EventType type;
    InputKind kind;
};

constexpr std::array<ForwardedRow, 10> kForwardedRows = {{
    {ui::EventType::PointerDown, InputKind::Pointer},
    {ui::EventType::PointerMove, InputKind::Pointer},
    {ui::EventType::PointerUp, InputKind::Pointer},
    {ui::EventType::PointerCancel, InputKind::Pointer},
    {ui::EventType::Wheel, InputKind::Wheel},
    {ui::EventType::Pinch, InputKind::Pinch},
    {ui::EventType::Rotate, InputKind::Rotate},
    {ui::EventType::KeyDown, InputKind::Key},
    {ui::EventType::Text, InputKind::Text},
    {ui::EventType::KeyUp, InputKind::Key},
}};

// Upper bound on queued capture/release requests per entry (the no-router / router-full
// fallback). Requests past the bound are dropped; a well-behaved element queues a handful.
constexpr std::size_t kMaxPendingRequests = 64;

// True for the event types the spec gates on focus ("Keyboard/text/IME only when focused").
// The router already delivers key/text only to the focused node, so this gate is the
// belt-and-braces for direct scene dispatches (and a node focused by another path).
bool focus_gated(ui::EventType type) noexcept {
    switch (type) {
    case ui::EventType::KeyDown:
    case ui::EventType::KeyUp:
    case ui::EventType::Text:
    case ui::EventType::CompositionStart:
    case ui::EventType::CompositionUpdate:
    case ui::EventType::CompositionEnd:
    case ui::EventType::EditText:
        return true;
    default:
        return false;
    }
}

[[nodiscard]] bool node_focused(const ui::Node& node) noexcept {
    return ui::style::has_state(node.pseudo_state(), ui::style::PseudoState::Focus);
}

// The normalized input type for a scene event type. Only forwarded types reach the thunk, but
// the mapping stays total rather than trusting the table.
[[nodiscard]] ui::InputEventType normalized_type(ui::EventType type) noexcept {
    switch (type) {
    case ui::EventType::PointerDown:
        return ui::InputEventType::PointerDown;
    case ui::EventType::PointerMove:
        return ui::InputEventType::PointerMove;
    case ui::EventType::PointerUp:
        return ui::InputEventType::PointerUp;
    case ui::EventType::PointerCancel:
        return ui::InputEventType::PointerCancel;
    case ui::EventType::Wheel:
        return ui::InputEventType::Wheel;
    case ui::EventType::KeyDown:
        return ui::InputEventType::KeyDown;
    case ui::EventType::KeyUp:
        return ui::InputEventType::KeyUp;
    case ui::EventType::Text:
        return ui::InputEventType::Text;
    case ui::EventType::CompositionStart:
        return ui::InputEventType::CompositionStart;
    case ui::EventType::CompositionUpdate:
        return ui::InputEventType::CompositionUpdate;
    case ui::EventType::CompositionEnd:
        return ui::InputEventType::CompositionEnd;
    case ui::EventType::EditText:
        return ui::InputEventType::EditText;
    default:
        return ui::InputEventType::PointerMove;
    }
}

// Rebuilds the normalized input event from the scene event the binding received. The binding
// copy already carries node-space pointer coordinates (see `run_bindings_in_node_space`), so
// `x`/`y` here are element-local for pointer events; the thunk passes the mapped wheel
// coordinates in `local_x`/`local_y`. The borrowed text payload is copied into the bounded
// inline buffer (clamped like the composition producer clamps it).
[[nodiscard]] ui::InputEvent rebuild_input(const ui::Event& event, float local_x, float local_y) {
    ui::InputEvent input;
    input.type = normalized_type(event.type);
    input.x = local_x;
    input.y = local_y;
    input.pointer_id = event.pointer_id;
    input.pointer_kind = event.pointer_kind;
    input.button = event.button;
    input.pressure = event.pressure;
    input.timestamp_s = event.timestamp_s;
    input.is_primary = event.is_primary;
    input.modifiers = event.modifiers;
    input.key = event.key;
    input.text_codepoint = event.text_codepoint;
    input.repeat = event.repeat;
    input.volume_direction = event.volume_direction;
    if (event.type == ui::EventType::Wheel) {
        input.dx = event.scroll_x;
        input.dy = event.scroll_y;
    }
    const std::string_view bytes = event.text_bytes();
    const std::size_t count = std::min(bytes.size(), ui::kMaxEditTextBytes);
    for (std::size_t i = 0; i < count; ++i) {
        input.text[i] = bytes[i];
    }
    input.text_size = static_cast<std::uint32_t>(count);
    input.text_truncated = event.text_truncated || bytes.size() > count;
    input.selection_start = event.selection_start;
    input.selection_end = event.selection_end;
    return input;
}

bool is_resource_kind(PropType kind) noexcept {
    return kind == PropType::Texture || kind == PropType::Buffer || kind == PropType::Node;
}

// One emitted value against one schema field's element kind, following `PropertyBag`'s kind
// rules (resources match on the shared id storage - defensive only today, since
// `validate_manifest` rejects resource payload fields; everything else on the variant kind).
[[nodiscard]] bool value_matches(PropType expected, const PropertyValue& value) noexcept {
    if (is_resource_kind(expected)) {
        return value.as_resource().has_value();
    }
    return value.kind() == expected;
}

// Exact-consumption match of emitted values against schema fields: scalar fields take exactly
// one value, array fields take zero or more values of their element kind. Computed back to
// front (the array term reads the same row's next cell), so a mid-schema array field matches
// whenever any split does; the emitter's intent is otherwise unrecoverable from positional
// values (spec section 8).
[[nodiscard]] bool payload_matches(const std::vector<PayloadField>& fields,
                                   const std::vector<PropertyValue>& values) {
    const std::size_t field_count = fields.size();
    const std::size_t value_count = values.size();
    std::vector<char> next(value_count + 1, 0);
    next[value_count] = 1; // no fields left: only the empty tail matches
    std::vector<char> current(value_count + 1, 0);
    for (std::size_t field = field_count; field-- > 0;) {
        const PayloadField& schema = fields[field];
        current[value_count] = schema.is_array != 0 ? next[value_count] : 0;
        for (std::size_t at = value_count; at-- > 0;) {
            const bool kind_ok = value_matches(schema.type, values[at]);
            if (schema.is_array) {
                current[at] = (next[at] != 0 || (kind_ok && current[at + 1] != 0)) ? 1 : 0;
            } else {
                current[at] = (kind_ok && next[at + 1] != 0) ? 1 : 0;
            }
        }
        next.swap(current);
    }
    return next[0] != 0;
}

bool queued(const std::vector<std::uint32_t>& requests, std::uint32_t pointer_id) noexcept {
    return std::ranges::find(requests, pointer_id) != requests.end();
}

void queue_request(std::vector<std::uint32_t>& requests, std::uint32_t pointer_id) {
    if (!queued(requests, pointer_id) && requests.size() < kMaxPendingRequests) {
        requests.push_back(pointer_id);
    }
}

void dequeue_request(std::vector<std::uint32_t>& requests, std::uint32_t pointer_id) noexcept {
    const auto found = std::ranges::find(requests, pointer_id);
    if (found != requests.end()) {
        requests.erase(found);
    }
}

// The element-facing gesture of a scene Pinch/Rotate event: x/y are already element-local (the
// binding copy), the rest comes from the borrowed arena payload.
[[nodiscard]] ElementGestureEvent gesture_input(const ui::Event& event,
                                                const ui::GestureEvent& gesture) {
    ElementGestureEvent out;
    out.kind = gesture.kind;
    out.phase = gesture.phase;
    out.local_x = event.x;
    out.local_y = event.y;
    out.velocity_x = gesture.velocity_x;
    out.velocity_y = gesture.velocity_y;
    out.scale = gesture.scale;
    out.rotation = gesture.rotation;
    out.pointer_kind = gesture.pointer_kind;
    return out;
}

} // namespace

void ElementSceneHost::install_input_forwarding(Entry& entry) {
    entry.input_bound = 0;
    const ElementManifest* manifest = entry.host != nullptr ? entry.host->manifest() : nullptr;
    if (manifest == nullptr || entry.node == nullptr || entry.input_forwarder == nullptr) {
        return;
    }
    for (std::size_t i = 0; i < kForwardedRows.size(); ++i) {
        const ForwardedRow& row = kForwardedRows[i];
        if (!manifest->wants_input(row.kind)) {
            continue;
        }
        if (entry.node->bind_event(row.type, &ElementSceneHost::forward_input_event,
                                   entry.input_forwarder.get())) {
            entry.input_bound |= std::uint32_t{1} << i;
        }
    }
}

void ElementSceneHost::remove_input_forwarding(Entry& entry) noexcept {
    if (entry.node != nullptr && entry.input_forwarder != nullptr) {
        for (std::size_t i = 0; i < kForwardedRows.size(); ++i) {
            if ((entry.input_bound & (std::uint32_t{1} << i)) != 0u) {
                (void)entry.node->unbind_event(kForwardedRows[i].type, entry.input_forwarder.get());
            }
        }
    }
    entry.input_bound = 0;
    entry.pending_captures.clear();
    entry.pending_releases.clear();
    entry.pending_focus = false;
}

void ElementSceneHost::apply_requests(Entry& entry, const CustomEventDispatch& dispatch) {
    // Releases first: a release also cancels any queued capture for the same pointer (and the
    // router's implicit capture), after which an explicit capture re-asserts cleanly.
    for (const std::uint32_t pointer_id : dispatch.releases()) {
        dequeue_request(entry.pending_captures, pointer_id);
        if (input_router_ != nullptr) {
            dequeue_request(entry.pending_releases, pointer_id);
            input_router_->release_pointer_capture(pointer_id);
        } else {
            queue_request(entry.pending_releases, pointer_id);
        }
    }
    for (const std::uint32_t pointer_id : dispatch.captures()) {
        dequeue_request(entry.pending_releases, pointer_id);
        bool applied = false;
        if (input_router_ != nullptr) {
            applied = input_router_->set_pointer_capture(entry.node, pointer_id);
        }
        if (applied) {
            dequeue_request(entry.pending_captures, pointer_id);
        } else {
            queue_request(entry.pending_captures, pointer_id);
        }
    }
    if (dispatch.focus_requested()) {
        // Also queued when the router refuses (node not attached/focusable yet): the retry at
        // the next forwarded event applies it once the scene facts catch up.
        entry.pending_focus = true;
        if (input_router_ != nullptr && input_router_->focus_manager().request_focus(entry.node)) {
            entry.pending_focus = false;
        }
    }
}

void ElementSceneHost::flush_pending_requests(Entry& entry) {
    if (input_router_ == nullptr) {
        return;
    }
    // Snapshot-then-clear: applying a scratch copy keeps the entry's queues owned by this call
    // even when a request re-enters scene dispatch (a focus request dispatches Focus/Blur).
    std::vector<std::uint32_t> releases = std::move(entry.pending_releases);
    std::vector<std::uint32_t> captures = std::move(entry.pending_captures);
    entry.pending_releases.clear();
    entry.pending_captures.clear();
    for (const std::uint32_t pointer_id : releases) {
        input_router_->release_pointer_capture(pointer_id);
    }
    for (const std::uint32_t pointer_id : captures) {
        if (!input_router_->set_pointer_capture(entry.node, pointer_id)) {
            queue_request(entry.pending_captures, pointer_id);
        }
    }
    if (entry.pending_focus && input_router_->focus_manager().request_focus(entry.node)) {
        entry.pending_focus = false;
    }
}

void ElementSceneHost::deliver_custom_events(Entry& entry) {
    if (entry.host == nullptr) {
        return;
    }
    const ElementManifest* manifest = entry.host->manifest();
    if (manifest == nullptr) {
        return;
    }
    // Copy the recorder's emissions: a sink that re-enters input (or detaches this node) resets
    // the host recorder, and the copy keeps this delivery's payloads stable regardless.
    const std::vector<EmittedEvent> emitted = entry.host->dispatch().emitted();
    if (!custom_event_sink_) {
        entry.dropped_events += emitted.size();
        return;
    }
    ui::Node* const node = entry.node;
    for (const EmittedEvent& event : emitted) {
        Entry* current = find(*node);
        if (current == nullptr || current->host == nullptr ||
            current->host->manifest() == nullptr) {
            break; // the sink detached this element mid-delivery: stop, payloads stay counted
        }
        const EventSchema* schema = current->host->manifest()->find_event(event.name);
        if (schema == nullptr || !payload_matches(schema->payload, event.fields)) {
            current->dropped_events += 1;
            continue;
        }
        custom_event_sink_(*this, *node, event);
    }
}

void ElementSceneHost::forward_input_event(void* context, const ui::Event& event) {
    const auto* forwarder = static_cast<const InputForwarder*>(context);
    if (forwarder == nullptr || forwarder->bridge == nullptr || forwarder->node == nullptr) {
        return;
    }
    ElementSceneHost& bridge = *forwarder->bridge;
    ui::Node& node = *forwarder->node;
    // Complete deferred detaches for OTHER nodes and retire their tokens first (spec §8):
    // queued while an earlier thunk was in flight, safe now because that dispatch's loops are
    // done - except this node's own loop, which is live the moment we run (unbinding it here
    // would invalidate the table this loop walks), so its queue waits for the embedding
    // loop's `complete_pending_detaches` call after dispatch.
    bridge.complete_detaches_for(&node);
    bridge.retire_forwarder_tokens();
    Entry* entry = bridge.find(node);
    ThunkDepth depth(bridge);
    (void)depth;
    if (entry == nullptr || entry->host == nullptr || entry->input_forwarder.get() != forwarder) {
        return;
    }
    if (entry->host->state() == ElementState::Parked) {
        return; // parked elements receive nothing, though their bindings stay installed
    }
    if (focus_gated(event.type) && !node_focused(node)) {
        return; // keyboard/text/IME only when focused (spec section 8)
    }
    bridge.flush_pending_requests(*entry);

    if (event.type == ui::EventType::Pinch || event.type == ui::EventType::Rotate) {
        bridge.forward_gesture(*entry, event);
        return;
    }

    // Element-local coordinates: pointer bindings already carry the node-space copy; wheel
    // bindings receive scene coordinates (it is not a pointer-position type), so map here.
    float local_x = event.x;
    float local_y = event.y;
    if (event.type == ui::EventType::Wheel) {
        rendering::rhi::Mat3 inverse;
        if (node.world_transform().try_inverse(inverse)) {
            inverse.transform_point(event.x, event.y, local_x, local_y);
        } else {
            const rendering::rhi::Rect world = node.world_bounds();
            local_x = event.x - world.x;
            local_y = event.y - world.y;
        }
    }

    const auto part = entry->host->hit_test_part(local_x, local_y);
    if (!part) {
        return; // a disabled element refuses picking; an erroring one was just disabled by it
    }

    ElementEvent element_event;
    element_event.event = rebuild_input(event, local_x, local_y);
    element_event.local_x = local_x;
    element_event.local_y = local_y;
    element_event.part_id = *part;
    element_event.frame = entry->frame;

    const auto result = entry->host->dispatch_event(element_event);
    if (!result) {
        return; // the element threw and is disabled now: no requests, no events, no stop
    }
    bridge.finish_dispatch(*entry, event, *result);
    if (bridge.input_event_sink_) {
        bridge.input_event_sink_(bridge, node, element_event);
    }
}

void ElementSceneHost::forward_gesture(Entry& entry, const ui::Event& event) {
    if (event.gesture == nullptr) {
        return; // only the gesture pipeline carries the payload
    }
    ElementGestureEvent gesture = gesture_input(event, *event.gesture);
    const auto part = entry.host->hit_test_part(gesture.local_x, gesture.local_y);
    if (!part) {
        return;
    }
    gesture.part_id = *part;
    gesture.frame = entry.frame;
    const auto result = entry.host->dispatch_gesture(gesture);
    if (!result) {
        return;
    }
    finish_dispatch(entry, event, *result);
}

void ElementSceneHost::finish_dispatch(Entry& entry, const ui::Event& event, EventResult result) {
    const CustomEventDispatch& dispatch = entry.host->dispatch();
    entry.last_default_prevented = dispatch.default_prevented();
    apply_requests(entry, dispatch);
    if (dispatch.default_prevented()) {
        // The codegen adapter pattern (#1327): the request rides back on the event copy's
        // mutable flag, so the router's default actions (Tab traversal, wheel scroll) see it.
        event.prevent_default = true;
    }
    if (result == EventResult::HandledAndStop) {
        // `stopped` is mutable precisely so this binding-copy write reaches the dispatch
        // (ADR-100); `run_bindings_in_node_space` carries it back for pointer-position types.
        event.stop_propagation();
    }
    deliver_custom_events(entry);
}

} // namespace tessera::element
