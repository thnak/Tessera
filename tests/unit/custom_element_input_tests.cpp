// SPDX-License-Identifier: MIT
//
// Custom-element input forwarding (issue #1432 slice 3, spec section 8): scene events reach
// `on_event` with element-local coordinates (including negative/past-edge under capture), the
// `hit_test_part` refinement stamps `part_id`, `EventResult` maps onto propagation (Ignored
// bubbles, HandledAndStop does not), manifest `input` and focus gate key/text/wheel delivery,
// parked/disabled elements receive nothing, and a full user binding table starves forwarding
// without eviction. The typed-out and capture halves are custom_element_events_tests.cpp and
// custom_element_capture_tests.cpp.

#include "custom_element_input_test_support.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/node_builder.hpp"

#include <memory>

namespace {

using namespace custom_element_input_test;

void test_pointer_forwarding_local_coords() {
    note_case("pointer down/move/up/cancel reach on_event node-local through the router");
    InputFixture fix;
    Scene scene;
    expect(fix.register_pad(*scene.child).has_value(), "register ok");
    InputElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    if (created == nullptr) {
        return;
    }
    created->part_value = 7;
    ui::InputRouter router;
    // Down inside (scene 50,40 -> local 30,20), move outside past the right/bottom edges under
    // the router's implicit capture (scene 190,100 -> local 170,80), up outside, then a fresh
    // down + cancel far outside on the negative side (scene -40,-10 -> local -60,-30).
    const auto down = router.dispatch(scene.root, pointer(ui::InputEventType::PointerDown, 50, 40));
    expect(down.dispatched && down.target == scene.child, "down dispatched to the element node");
    (void)router.dispatch(scene.root, pointer(ui::InputEventType::PointerMove, 190, 100));
    (void)router.dispatch(scene.root, pointer(ui::InputEventType::PointerUp, 190, 100));
    (void)router.dispatch(scene.root, pointer(ui::InputEventType::PointerDown, 50, 40));
    (void)router.dispatch(scene.root, pointer(ui::InputEventType::PointerCancel, -40, -10));

    expect(created->events.size() == 5, "down/move/up/down/cancel all forwarded");
    if (created->events.size() == 5) {
        expect(created->events[0].type == ui::InputEventType::PointerDown &&
                   near(created->events[0].local_x, 30.0) && near(created->events[0].local_y, 20.0),
               "down arrived node-local");
        expect(created->events[1].type == ui::InputEventType::PointerMove &&
                   near(created->events[1].local_x, 170.0) &&
                   near(created->events[1].local_y, 80.0),
               "move under capture arrived past the edge");
        expect(created->events[2].type == ui::InputEventType::PointerUp &&
                   near(created->events[2].local_x, 170.0) &&
                   near(created->events[2].local_y, 80.0),
               "up under capture arrived past the edge");
        expect(created->events[4].type == ui::InputEventType::PointerCancel &&
                   near(created->events[4].local_x, -60.0) &&
                   near(created->events[4].local_y, -30.0),
               "cancel under capture arrived at negative local coords");
        for (const auto& recorded : created->events) {
            expect(recorded.part_id == 7, "hit_test_part refined every event's part_id");
        }
    }
    expect(created->part_queries.size() == 5, "hit_test_part queried once per event");
    if (created->part_queries.size() == 5) {
        expect(near(created->part_queries[0].first, 30.0) &&
                   near(created->part_queries[0].second, 20.0),
               "part query used the local point");
        expect(near(created->part_queries[4].first, -60.0) &&
                   near(created->part_queries[4].second, -30.0),
               "part query used the negative local point under capture");
    }
    expect(fix.bridge.input_installed(*scene.child) == 8,
           "all eight priority rows installed on a clean node (the shared cap)");
    expect(fix.bridge.detach(*scene.child).has_value(), "detach ok");
}

void test_result_mapping() {
    note_case("Ignored bubbles to the parent, HandledAndStop stops, recorder stop folds in");
    // The bubble pin uses Wheel: bindings bubble only for Click/Wheel/Focus/Blur and the
    // animation family in `dispatch_event_to` (pointer bindings are target-only - the scene's
    // documented rule), so a parent PointerDown binding would never observe the bubble.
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

    created->next_result = element::EventResult::Ignored;
    expect(dispatch_to_child(scene, ui::EventType::Wheel), "ignored wheel dispatched");
    expect(parent_hits == 1, "Ignored bubbles to the parent binding");

    ui::InputRouter router;
    created->next_result = element::EventResult::Handled;
    ui::InputEvent wheel_input = pointer(ui::InputEventType::Wheel, 50, 40);
    (void)router.dispatch(scene.root, wheel_input);
    expect(parent_hits == 2, "Handled still bubbles (nothing is marked handled for bindings)");

    created->next_result = element::EventResult::HandledAndStop;
    // Direct scene dispatch at the Target phase: the binding copy's mutable `stopped` must
    // reach `dispatch_event_to`, so the bubble binding on the parent never runs.
    expect(dispatch_to_child(scene, ui::EventType::Wheel), "stopped wheel dispatched");
    expect(parent_hits == 2, "HandledAndStop stopped the bubble to the parent");

    // The router path (real InputRouter::dispatch, per the brief's integration pin).
    (void)router.dispatch(scene.root, wheel_input);
    expect(parent_hits == 2, "HandledAndStop stopped the bubble through the real router");

    // `stop_propagation()` on the recorder folds into HandledAndStop at the host (slice 1 rule),
    // here with the element itself returning Ignored.
    created->next_result = element::EventResult::Ignored;
    created->stop_on_event = true;
    expect(dispatch_to_child(scene, ui::EventType::Wheel), "recorder-stop wheel dispatched");
    expect(parent_hits == 2, "recorder stop_propagation stopped the bubble");
    expect(fix.bridge.detach(*scene.child).has_value(), "detach ok");
}

void test_wheel_and_key_gating() {
    note_case("wheel/key/text gated by manifest input and focus; gamepad installs nothing");
    InputFixture fix;
    Scene scene;
    element::ElementManifest pointer_only = input_manifest();
    pointer_only.input = {element::InputKind::Pointer};
    expect(
        fix.bridge
            .register_element(*scene.child, fix.registry, pointer_only, full_props(), fix.frame())
            .has_value(),
        "pointer-only register ok");
    InputElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    if (created == nullptr) {
        return;
    }
    expect(fix.bridge.input_installed(*scene.child) == 4,
           "pointer-only manifest installs exactly the four pointer bindings");
    expect(dispatch_to_child(scene, ui::EventType::Wheel), "wheel dispatched without delivery");
    expect(created->events.empty(), "undeclared wheel delivered nothing");
    expect(dispatch_to_child(scene, ui::EventType::KeyDown), "key dispatched without delivery");
    expect(created->events.empty(), "undeclared key delivered nothing");
    expect(fix.bridge.detach(*scene.child).has_value(), "pointer-only detach ok");

    // The full manifest: wheel forwards (node-local through the bridge's own mapping), and
    // key/text forward only once the node is focused.
    expect(fix.register_pad(*scene.child).has_value(), "full register ok");
    created = fix.last_created();
    expect(created != nullptr, "full instance created");
    if (created == nullptr) {
        return;
    }
    ui::Event wheel;
    wheel.type = ui::EventType::Wheel;
    wheel.x = 150.0f;
    wheel.y = 90.0f;
    wheel.scroll_x = 3.0f;
    wheel.scroll_y = -2.0f;
    expect(ui::dispatch_event_to(*scene.child, wheel), "wheel dispatched");
    expect(created->events.size() == 1 && created->events[0].type == ui::InputEventType::Wheel &&
               near(created->events[0].local_x, 130.0) && near(created->events[0].local_y, 70.0) &&
               near(created->events[0].dx, 3.0) && near(created->events[0].dy, -2.0),
           "wheel arrived node-local with its deltas");

    ui::Event key;
    key.type = ui::EventType::KeyDown;
    key.key = 65;
    expect(ui::dispatch_event_to(*scene.child, key), "key dispatched to unfocused element");
    expect(created->events.size() == 1, "unfocused key delivered nothing (focus gate)");

    scene.child->set_pseudo_state(ui::style::PseudoState::Focus, true);
    key = ui::Event{};
    key.type = ui::EventType::KeyDown;
    key.key = 65;
    expect(ui::dispatch_event_to(*scene.child, key), "key dispatched to focused element");
    expect(created->events.size() == 2 && created->events[1].type == ui::InputEventType::KeyDown &&
               created->events[1].key == 65,
           "focused key delivered with its code");

    ui::Event text;
    text.type = ui::EventType::Text;
    text.text_codepoint = 97;
    expect(ui::dispatch_event_to(*scene.child, text), "text dispatched to focused element");
    expect(created->events.size() == 3 && created->events[2].type == ui::InputEventType::Text &&
               created->events[2].text_codepoint == 97,
           "focused text delivered");

    scene.child->set_pseudo_state(ui::style::PseudoState::Focus, false);
    text = ui::Event{};
    text.type = ui::EventType::Text;
    text.text_codepoint = 98;
    expect(ui::dispatch_event_to(*scene.child, text), "text dispatched after blur");
    expect(created->events.size() == 3, "blurred text delivered nothing (focus gate)");

    // Manifest `focusable` stamps the node, so the router can focus it at all.
    expect(scene.child->focusable(), "manifest focusable stamped the node");
    expect(fix.bridge.detach(*scene.child).has_value(), "full detach ok");
}

void test_park_and_disabled_suppression() {
    note_case("parked and disabled elements receive nothing; a throwing on_event disables");
    InputFixture fix;
    Scene scene;
    expect(fix.register_pad(*scene.child).has_value(), "register ok");
    InputElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    if (created == nullptr) {
        return;
    }
    int parent_hits = 0;
    // Wheel again for the bubble observation (pointer bindings are target-only).
    expect(scene.root.bind_event(ui::EventType::Wheel, &user_binding, &parent_hits),
           "parent binding installed");

    expect(fix.bridge.park(*scene.child).has_value(), "park ok");
    expect(dispatch_to_child(scene, ui::EventType::Wheel), "parked wheel dispatched");
    expect(created->events.empty(), "parked element received nothing");
    expect(parent_hits == 1, "parked event bubbled normally (bindings exist but suppress)");
    expect(fix.bridge.unpark(*scene.child).has_value(), "unpark ok");
    expect(dispatch_to_child(scene, ui::EventType::PointerDown), "unparked down dispatched");
    expect(created->events.size() == 1, "unparked element receives again");

    created->throw_on_event = true;
    created->next_result = element::EventResult::HandledAndStop;
    const int before = parent_hits;
    expect(dispatch_to_child(scene, ui::EventType::Wheel), "throwing wheel dispatched");
    expect(parent_hits == before + 1, "throwing on_event changed no propagation");
    expect(fix.bridge.snapshot(*scene.child).state == element::ElementState::Disabled,
           "a throwing on_event disabled the element");
    created->throw_on_event = false;
    expect(dispatch_to_child(scene, ui::EventType::PointerDown), "disabled down dispatched");
    expect(created->events.size() == 1, "disabled element receives nothing further");
    expect(fix.bridge.detach(*scene.child).has_value(), "detach of disabled ok");
}

void test_throwing_part_suppression() {
    note_case("a throwing hit_test_part disables and delivers nothing");
    InputFixture fix;
    Scene scene;
    expect(fix.register_pad(*scene.child).has_value(), "register ok");
    InputElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    if (created == nullptr) {
        return;
    }
    created->throw_on_part = true;
    expect(dispatch_to_child(scene, ui::EventType::PointerDown), "down dispatched");
    expect(created->events.empty(), "throwing part delivered no event");
    expect(fix.bridge.snapshot(*scene.child).state == element::ElementState::Disabled,
           "throwing hit_test_part disabled the element");
    expect(fix.bridge.detach(*scene.child).has_value(), "detach ok");
}

void test_full_table_detach_completeness() {
    note_case("full user table starves forwarding; detach leaves user bindings firing");
    InputFixture fix;
    Scene scene;
    int user_hits = 0;
    for (int i = 0; i < 8; ++i) {
        expect(scene.child->bind_event(ui::EventType::PointerMove, &user_binding, &user_hits),
               "user binding installed");
    }
    expect(fix.register_pad(*scene.child).has_value(), "register succeeds under a full table");
    InputElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    if (created == nullptr) {
        return;
    }
    expect(fix.bridge.input_installed(*scene.child) == 0,
           "zero forwarding bindings fit under the full table");
    expect(dispatch_to_child(scene, ui::EventType::PointerMove), "move dispatched");
    expect(user_hits == 8, "all eight user bindings still fired");
    expect(created->events.empty(), "the starved element received nothing");
    expect(fix.bridge.detach(*scene.child).has_value(), "detach ok");
    expect(scene.child->event_bindings().size() == 8, "detach removed none of the user bindings");
    expect(dispatch_to_child(scene, ui::EventType::PointerMove), "post-detach move dispatched");
    // detach() destroys the element, so `created` is dangling here and is not read. A forwarding
    // binding left behind would call into the dead element during the dispatch above, which is what
    // a sanitizer build of this case catches.
    expect(user_hits == 16, "user bindings still fire after detach");
}

void test_id_change_removes_old_bindings() {
    note_case("id-change re-attach removes the old instance's bindings only");
    InputFixture fix;
    Scene scene;
    element::ElementRegistry registry;
    registry.register_element("Pad", &make_input_element);
    registry.register_element("Meter", &make_input_element);
    element::ElementManifest meter = input_manifest();
    meter.id = "Meter";
    meter.cpp_class = "app::Meter";
    meter.source = "ui/elements/Meter.cpp";
    expect(fix.register_pad(*scene.child).has_value(), "Pad register ok");
    expect(fix.last_created() != nullptr, "Pad instance created");
    expect(fix.bridge.input_installed(*scene.child) == 8, "Pad bindings installed");
    expect(fix.bridge.register_element(*scene.child, registry, meter, full_props(), fix.frame())
               .has_value(),
           "id-change re-attach ok");
    InputElement* meter_element = fix.last_created();
    // The freed Pad's address may be reused by the Meter allocation, so freshness is proven by
    // the factory count + the new instance's own log below, never by comparing against `pad`.
    expect(meter_element != nullptr, "Meter instance created");
    expect(g_created.size() == 2, "the factory ran again for the new id");
    expect(fix.bridge.input_installed(*scene.child) == 8,
           "Meter bindings installed (the old eight left with the Pad)");
    expect(dispatch_to_child(scene, ui::EventType::PointerDown), "down dispatched");
    expect(meter_element != nullptr && meter_element->events.size() == 1,
           "the Meter received the down");
    expect(fix.bridge.detach(*scene.child).has_value(), "detach ok");
    expect(scene.child->event_bindings().empty(), "no forwarding binding survived detach");
}

void test_host_destruction_uninstalls() {
    note_case("destroying the bridge unbinds forwardings and detaches without touching the node");
    InputFixture fix;
    Scene scene;
    {
        element::ElementSceneHost scoped;
        expect(scoped
                   .register_element(*scene.child, fix.registry, fix.manifest, full_props(),
                                     fix.frame())
                   .has_value(),
               "scoped register ok");
        expect(scoped.input_installed(*scene.child) == 8, "scoped bindings installed");
    }
    expect(scene.child->event_bindings().empty(), "host destruction uninstalled every forwarding");
    ui::InputRouter router;
    // The element died with the host, so it cannot be inspected: a forwarding left behind would
    // call into the freed element during this dispatch, which a sanitizer build of this case
    // reports.
    const auto down = router.dispatch(scene.root, pointer(ui::InputEventType::PointerDown, 50, 40));
    expect(!down.default_prevented, "no delivery after host destruction");
}

void test_tab_prevent_default_via_router() {
    note_case("prevent_default on Tab is recorded and suppresses traversal through the router");
    InputFixture fix;
    Scene scene;
    ui::Node* sibling = &scene.root.add_child(std::make_unique<ui::Node>(3));
    sibling->set_bounds({130, 20, 80, 60});
    sibling->set_focusable(true);
    expect(fix.register_pad(*scene.child).has_value(), "register ok");
    InputElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    if (created == nullptr) {
        return;
    }
    ui::InputRouter router;
    router.focus_manager().set_root(scene.root);
    expect(router.focus_manager().request_focus(scene.child), "element focused directly");
    created->prevent_default_on_event = true;
    const auto tab =
        router.dispatch(scene.root, key_event(ui::InputEventType::KeyDown, tessera::ui::key::kTab));
    expect(tab.default_prevented, "the router reports the default prevented");
    expect(!tab.focus_moved, "Tab traversal was suppressed");
    expect(router.focus_manager().focused() == scene.child, "focus stayed on the element");
    expect(fix.bridge.last_default_prevented(*scene.child),
           "the bridge recorded the prevent_default outcome");
    expect(fix.bridge.detach(*scene.child).has_value(), "detach ok");
}

} // namespace

int main() {
    test_pointer_forwarding_local_coords();
    test_result_mapping();
    test_wheel_and_key_gating();
    test_park_and_disabled_suppression();
    test_throwing_part_suppression();
    test_full_table_detach_completeness();
    test_id_change_removes_old_bindings();
    test_host_destruction_uninstalls();
    test_tab_prevent_default_via_router();
    return g_failures == 0 ? 0 : 1;
}
