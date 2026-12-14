// SPDX-License-Identifier: MIT
//
// Recorder requests wired to scene state (issue #1432 slice 3, spec section 8):
// `capture_pointer`/`release_pointer` drive the borrowed `InputRouter`'s capture map (plus the
// bounded-map-full queue), `request_focus` drives its `FocusManager`, and with no router
// installed the requests queue on the entry (queryable, dropped at detach, flushed at the next
// forwarded event once a router exists). Integration drives the real `InputRouter::dispatch`
// for the capture and stop cases, mirroring canvas_pointer_tests.

#include "custom_element_input_test_support.hpp"
#include "tessera/ui/key_code.hpp"

#include <memory>

namespace {

using namespace custom_element_input_test;

void test_capture_with_router() {
    note_case("capture_pointer captures the node; the next move routes outside; release restores");
    InputFixture fix;
    Scene scene;
    expect(fix.register_pad(*scene.child).has_value(), "register ok");
    InputElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    if (created == nullptr) {
        return;
    }
    ui::InputRouter router;
    fix.bridge.set_input_router(&router);
    created->capture_on_event = {5};
    // Down on pointer 5: implicit capture lands on the child anyway; the explicit request then
    // re-asserts the same target - and the move outside still routes to the element.
    (void)router.dispatch(scene.root, pointer(ui::InputEventType::PointerDown, 50, 40, 5));
    expect(router.captured(5) == scene.child, "pointer 5 captured to the element node");
    (void)router.dispatch(scene.root, pointer(ui::InputEventType::PointerMove, 250, 150, 5));
    expect(created->events.size() == 2 &&
               created->events[1].type == ui::InputEventType::PointerMove &&
               near(created->events[1].local_x, 230.0) && near(created->events[1].local_y, 130.0),
           "move outside the box routed to the element under capture");
    (void)router.dispatch(scene.root, pointer(ui::InputEventType::PointerUp, 250, 150, 5));
    expect(router.captured(5) == nullptr, "up released the implicit capture");
    expect(fix.bridge.pending_captures(*scene.child) == 0, "nothing queued with a router");

    // Explicit capture for a pointer that never pressed: the request applies synchronously in
    // the thunk, and the next move (no down) routes to the element even far outside.
    created->capture_on_event = {7};
    (void)router.dispatch(scene.root, pointer(ui::InputEventType::PointerDown, 50, 40, 7));
    expect(router.captured(7) == scene.child, "explicit capture applied in dispatch");
    created->capture_on_event.clear();
    (void)router.dispatch(scene.root, pointer(ui::InputEventType::PointerMove, 290, 190, 7));
    expect(created->events.back().type == ui::InputEventType::PointerMove &&
               near(created->events.back().local_x, 270.0),
           "uncaptured-press move routed by the explicit capture");
    created->release_on_event = {7};
    (void)router.dispatch(scene.root, pointer(ui::InputEventType::PointerMove, 290, 190, 7));
    expect(router.captured(7) == nullptr, "release_pointer dropped the capture");
    (void)router.dispatch(scene.root, pointer(ui::InputEventType::PointerUp, 290, 190, 7));
    created->release_on_event.clear();
    created->capture_on_event.clear();
    expect(fix.bridge.detach(*scene.child).has_value(), "detach ok");
}

void test_focus_with_router() {
    note_case("request_focus focuses the node through the router's FocusManager");
    InputFixture fix;
    Scene scene;
    expect(fix.register_pad(*scene.child).has_value(), "register ok");
    InputElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    if (created == nullptr) {
        return;
    }
    ui::InputRouter router;
    fix.bridge.set_input_router(&router);
    router.focus_manager().set_root(scene.root);
    created->focus_on_event = true;
    expect(dispatch_to_child(scene, ui::EventType::PointerDown), "down dispatched");
    expect(router.focus_manager().focused() == scene.child,
           "request_focus moved scene focus to the element");
    expect(ui::style::has_state(scene.child->pseudo_state(), ui::style::PseudoState::Focus),
           "the :focus bit landed on the element node");
    expect(!fix.bridge.pending_focus_requested(*scene.child),
           "applied focus request is not left pending");
    // While focused, keyboard input reaches the element through the real router.
    created->focus_on_event = false;
    (void)router.dispatch(scene.root, key_event(ui::InputEventType::KeyDown, 65));
    expect(created->events.size() == 2 && created->events[1].type == ui::InputEventType::KeyDown,
           "key reached the focused element through the router");
    expect(fix.bridge.detach(*scene.child).has_value(), "detach ok");
}

void test_no_router_recording_fallback() {
    note_case("no router: capture/focus recorded per entry, flushed when one is installed");
    InputFixture fix;
    Scene scene;
    expect(fix.register_pad(*scene.child).has_value(), "register ok");
    InputElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    if (created == nullptr) {
        return;
    }
    created->capture_on_event = {9};
    created->focus_on_event = true;
    expect(dispatch_to_child(scene, ui::EventType::PointerDown), "down dispatched (no router)");
    expect(created->events.size() == 1, "the event itself still delivered");
    expect(fix.bridge.pending_captures(*scene.child) == 1, "capture recorded as pending");
    expect(fix.bridge.pending_focus_requested(*scene.child), "focus recorded as pending");
    ui::InputRouter router;
    (void)router.dispatch(scene.root, pointer(ui::InputEventType::PointerDown, 50, 40, 0));
    expect(router.captured(9) == nullptr, "nothing applied before the router exists");
    // The next forwarded event flushes the queue before on_event runs.
    fix.bridge.set_input_router(&router);
    created->capture_on_event.clear();
    created->focus_on_event = false;
    expect(dispatch_to_child(scene, ui::EventType::PointerDown), "second down dispatched");
    expect(router.captured(9) == scene.child, "queued capture flushed at the next event");
    expect(router.focus_manager().focused() == scene.child, "queued focus flushed too");
    expect(fix.bridge.pending_captures(*scene.child) == 0, "capture queue drained");
    expect(!fix.bridge.pending_focus_requested(*scene.child), "focus queue drained");
    expect(fix.bridge.detach(*scene.child).has_value(), "teardown detach ok");
}

void test_queued_requests_drop_at_detach() {
    note_case("detach drops queued requests; a re-register starts clean");
    InputFixture fix;
    Scene scene;
    expect(fix.register_pad(*scene.child).has_value(), "register ok");
    InputElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    if (created == nullptr) {
        return;
    }
    created->capture_on_event = {3};
    created->focus_on_event = true;
    expect(dispatch_to_child(scene, ui::EventType::PointerDown), "down dispatched (no router)");
    expect(fix.bridge.pending_captures(*scene.child) == 1, "capture queued");
    expect(fix.bridge.pending_focus_requested(*scene.child), "focus queued");
    expect(fix.bridge.detach(*scene.child).has_value(), "detach ok");
    expect(fix.bridge.pending_captures(*scene.child) == 0, "queue gone with the entry");
    expect(!fix.bridge.pending_focus_requested(*scene.child), "focus flag gone with the entry");
    expect(fix.register_pad(*scene.child).has_value(), "re-register ok");
    expect(fix.bridge.pending_captures(*scene.child) == 0, "fresh entry queues nothing");
    expect(fix.bridge.detach(*scene.child).has_value(), "final detach ok");
}

void test_bounded_capture_map_full() {
    note_case("router capture map full (8): overflow capture queues on the entry, retry applies");
    InputFixture fix;
    Scene scene;
    expect(fix.register_pad(*scene.child).has_value(), "register ok");
    InputElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    if (created == nullptr) {
        return;
    }
    ui::InputRouter router;
    (void)router.dispatch(scene.root, pointer(ui::InputEventType::PointerDown, 50, 40, 100));
    // root_ is now set; fill the map with the element's own node plus seven others (the bound
    // is 8 entries; set_pointer_capture only fails when a NEW entry is needed past the bound).
    ui::InputRouter full;
    (void)full.dispatch(scene.root, pointer(ui::InputEventType::PointerDown, 50, 40, 100));
    for (std::uint32_t id = 1; id <= 7; ++id) {
        expect(full.set_pointer_capture(scene.child, id), "map accepts the fill");
    }
    // The map now holds ids {100, 1..7} = 8 entries. A capture for a new id (42) is refused.
    fix.bridge.set_input_router(&full);
    created->capture_on_event = {42};
    expect(dispatch_to_child(scene, ui::EventType::PointerDown), "down dispatched (map full)");
    expect(full.captured(42) == nullptr, "refused capture did not land");
    expect(fix.bridge.pending_captures(*scene.child) == 1,
           "refused capture queued on the entry (named bounded-map behavior)");
    // Free one slot; the next forwarded event retries and applies the queued capture.
    full.release_pointer_capture(1);
    created->capture_on_event.clear();
    expect(dispatch_to_child(scene, ui::EventType::PointerDown), "retry down dispatched");
    expect(full.captured(42) == scene.child, "queued capture applied on retry");
    expect(fix.bridge.pending_captures(*scene.child) == 0, "queue drained after retry");
    expect(fix.bridge.detach(*scene.child).has_value(), "detach ok");
}

void test_requests_from_parked_or_disabled_never_apply() {
    note_case("parked/disabled elements issue no requests (on_event never runs)");
    InputFixture fix;
    Scene scene;
    expect(fix.register_pad(*scene.child).has_value(), "register ok");
    InputElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    if (created == nullptr) {
        return;
    }
    ui::InputRouter router;
    fix.bridge.set_input_router(&router);
    created->capture_on_event = {4};
    created->focus_on_event = true;
    expect(fix.bridge.park(*scene.child).has_value(), "park ok");
    expect(dispatch_to_child(scene, ui::EventType::PointerDown), "parked down dispatched");
    expect(router.captured(4) == nullptr, "parked capture request never issued");
    expect(router.focus_manager().focused() == nullptr, "parked focus request never issued");
    expect(fix.bridge.pending_captures(*scene.child) == 0, "nothing queued while parked");
    expect(!fix.bridge.pending_focus_requested(*scene.child), "no focus queued while parked");
    expect(fix.bridge.unpark(*scene.child).has_value(), "unpark ok");
    created->next_result = element::EventResult::HandledAndStop;
    created->throw_on_event = true;
    expect(dispatch_to_child(scene, ui::EventType::PointerDown), "throwing down dispatched");
    expect(router.captured(4) == nullptr, "a throwing on_event issued no capture");
    expect(fix.bridge.pending_captures(*scene.child) == 0, "nothing queued on the error path");
    expect(fix.bridge.detach(*scene.child).has_value(), "detach ok");
}

void test_capture_stop_integration() {
    note_case("integration: real router - capture survives outside, stop ends the bubble");
    // Two pins through the real InputRouter: (a) a captured outside move still reaches the
    // element (implicit capture, local coords past the edge); (b) HandledAndStop on a bubbling
    // type (Wheel - pointer bindings are target-only in this scene) ends the bubble, and
    // Ignored lets it through.
    InputFixture fix;
    Scene scene;
    expect(fix.register_pad(*scene.child).has_value(), "register ok");
    InputElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    if (created == nullptr) {
        return;
    }
    int parent_hits = 0;
    expect(scene.root.bind_event(ui::EventType::Wheel, &user_binding, &parent_hits),
           "parent wheel binding installed");
    ui::InputRouter router;
    fix.bridge.set_input_router(&router);
    (void)router.dispatch(scene.root, pointer(ui::InputEventType::PointerDown, 50, 40));
    (void)router.dispatch(scene.root, pointer(ui::InputEventType::PointerMove, 280, 180));
    expect(created->events.size() == 2 &&
               created->events[1].type == ui::InputEventType::PointerMove &&
               near(created->events[1].local_x, 260.0),
           "the captured outside move still reached the element");
    (void)router.dispatch(scene.root, pointer(ui::InputEventType::PointerUp, 280, 180));

    created->next_result = element::EventResult::HandledAndStop;
    ui::InputEvent wheel_input = pointer(ui::InputEventType::Wheel, 50, 40);
    (void)router.dispatch(scene.root, wheel_input);
    expect(parent_hits == 0, "HandledAndStop kept the parent silent through the router");
    created->next_result = element::EventResult::Ignored;
    (void)router.dispatch(scene.root, wheel_input);
    expect(parent_hits == 1, "Ignored bubbles to the parent through the router");
    expect(fix.bridge.detach(*scene.child).has_value(), "detach ok");
}

} // namespace

int main() {
    test_capture_with_router();
    test_focus_with_router();
    test_no_router_recording_fallback();
    test_queued_requests_drop_at_detach();
    test_bounded_capture_map_full();
    test_requests_from_parked_or_disabled_never_apply();
    test_capture_stop_integration();
    return g_failures == 0 ? 0 : 1;
}
