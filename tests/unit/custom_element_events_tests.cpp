// SPDX-License-Identifier: MIT
//
// Typed custom events out (issue #1432 slice 3, spec section 8): emitted events are validated
// against the manifest schema (unknown name / wrong count / wrong kind / array-vs-scalar all
// drop+count, never partial, never disabling the element), valid events reach the bridge sink
// synchronously in emission order after `on_event` (and after capture requests apply), before
// propagation continues, and a missing sink counts every valid emission as dropped. Array
// payload fields traverse exactly like the recorder's positional values (spec section 8).

#include "custom_element_input_test_support.hpp"

#include <string>
#include <vector>

namespace {

using namespace custom_element_input_test;

using element::PropertyValue;

std::vector<std::string> g_sink_log;
std::vector<element::EmittedEvent> g_sink_events;

void recording_sink(element::ElementSceneHost&, ui::Node&, const element::EmittedEvent& event) {
    g_sink_log.push_back("sink:" + event.name);
    g_sink_events.push_back(event);
}

bool sink_saw(const std::string& needle) {
    for (const std::string& entry : g_sink_log) {
        if (entry == needle) {
            return true;
        }
    }
    return false;
}

void reset_sink() {
    g_sink_log.clear();
    g_sink_events.clear();
}

void test_valid_delivery_in_order() {
    note_case("valid emissions deliver in order with typed fields, after on_event");
    InputFixture fix;
    Scene scene;
    expect(fix.register_pad(*scene.child).has_value(), "register ok");
    InputElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    if (created == nullptr) {
        return;
    }
    std::vector<std::string> order;
    created->log = &order;
    fix.bridge.set_custom_event_sink(
        [&order](element::ElementSceneHost&, ui::Node&, const element::EmittedEvent& event) {
            order.push_back("sink:" + event.name);
            g_sink_events.push_back(event);
        });
    g_sink_events.clear();
    created->emit_on_event = {
        emit("select", {PropertyValue::integer(7), PropertyValue::vec3({1.0f, 2.0f, 3.0f})}),
        emit("ping", {}),
    };
    expect(dispatch_to_child(scene, ui::EventType::PointerDown), "down dispatched");
    expect(order.size() == 3 && order[0] == "element" && order[1] == "sink:select" &&
               order[2] == "sink:ping",
           "events delivered in emission order right after on_event");
    expect(g_sink_events.size() == 2, "both valid events delivered");
    if (g_sink_events.size() == 2) {
        expect(g_sink_events[0].name == "select" && g_sink_events[0].fields.size() == 2 &&
                   g_sink_events[0].fields[0].as_int().value_or(0) == 7,
               "select carried its typed int field");
        const auto at = g_sink_events[0].fields[1].as_vec3();
        expect(at.has_value() && near((*at)[0], 1.0) && near((*at)[2], 3.0),
               "select carried its vec3 field");
        expect(g_sink_events[1].name == "ping" && g_sink_events[1].fields.empty(),
               "ping carried no fields");
    }
    expect(fix.bridge.dropped_events(*scene.child) == 0, "nothing dropped");
    expect(fix.bridge.detach(*scene.child).has_value(), "detach ok");
}

void test_invalid_emissions_drop_and_count() {
    note_case("unknown/wrong-count/wrong-kind/array-mismatch drop+count, never disable");
    InputFixture fix;
    Scene scene;
    expect(fix.register_pad(*scene.child).has_value(), "register ok");
    InputElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    if (created == nullptr) {
        return;
    }
    reset_sink();
    fix.bridge.set_custom_event_sink(&recording_sink);
    created->emit_on_event = {
        emit("nope", {}),                                                       // unknown name
        emit("select", {PropertyValue::integer(1)}),                            // too few
        emit("select", {PropertyValue::integer(1), PropertyValue::integer(2)}), // wrong kind
        emit("select", {PropertyValue::integer(1), PropertyValue::vec3({}),
                        PropertyValue::vec3({})}),                             // too many
        emit("burst", {PropertyValue::text("x")}),                             // array elem kind
        emit("burst", {}),                                                     // valid: empty array
        emit("burst", {PropertyValue::integer(1), PropertyValue::integer(2)}), // valid array
        emit("mix", {PropertyValue::text("n"), PropertyValue::text("t"),
                     PropertyValue::integer(3)}),                           // valid mid-array
        emit("mix", {PropertyValue::text("n"), PropertyValue::integer(3)}), // valid empty mid
        emit("mix", {PropertyValue::text("n"), PropertyValue::text("t"), PropertyValue::text("u"),
                     PropertyValue::integer(3)}), // valid array 2
        emit("mix", {PropertyValue::text("n"), PropertyValue::integer(3),
                     PropertyValue::text("late")}), // tail kind wrong
    };
    expect(dispatch_to_child(scene, ui::EventType::PointerDown), "down dispatched");
    expect(fix.bridge.dropped_events(*scene.child) == 6,
           "six invalid emissions dropped and counted");
    expect(g_sink_events.size() == 5, "five valid emissions delivered");
    if (g_sink_events.size() == 5) {
        expect(g_sink_events[0].name == "burst" && g_sink_events[0].fields.empty(),
               "empty array delivered");
        expect(g_sink_events[1].name == "burst" && g_sink_events[1].fields.size() == 2,
               "two-element array delivered");
        expect(g_sink_events[2].name == "mix" && g_sink_events[2].fields.size() == 3,
               "one-tag mix delivered");
        expect(g_sink_events[3].name == "mix" && g_sink_events[3].fields.size() == 2,
               "empty-mid-array mix delivered");
        expect(g_sink_events[4].name == "mix" && g_sink_events[4].fields.size() == 4,
               "two-tag mix delivered");
    }
    expect(fix.bridge.snapshot(*scene.child).state == element::ElementState::Attached,
           "dropped events never disabled the element");
    // The element keeps working after the drops.
    reset_sink();
    created->emit_on_event = {emit("ping", {})};
    expect(dispatch_to_child(scene, ui::EventType::PointerDown), "second down dispatched");
    expect(sink_saw("sink:ping"), "element still delivers after drops");
    expect(fix.bridge.dropped_events(*scene.child) == 6, "no further drops");
    expect(fix.bridge.detach(*scene.child).has_value(), "detach ok");
}

void test_no_sink_counts() {
    note_case("valid emissions with no sink installed count as dropped, never crash");
    InputFixture fix;
    Scene scene;
    expect(fix.register_pad(*scene.child).has_value(), "register ok");
    InputElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    if (created == nullptr) {
        return;
    }
    expect(!fix.bridge.has_custom_event_sink(), "no sink installed");
    created->emit_on_event = {
        emit("ping", {}),
        emit("nope", {}),
        emit("select", {PropertyValue::integer(1), PropertyValue::vec3({})}),
    };
    expect(dispatch_to_child(scene, ui::EventType::PointerDown), "down dispatched");
    expect(fix.bridge.dropped_events(*scene.child) == 3,
           "every emission counted with no sink (valid and invalid alike)");
    expect(fix.bridge.snapshot(*scene.child).state == element::ElementState::Attached,
           "element unaffected by sink-less drops");
    expect(fix.bridge.detach(*scene.child).has_value(), "detach ok");
}

void test_sink_ordering_vs_stop_and_capture() {
    note_case("sink runs after capture application and before the bubble continues");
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
    reset_sink();
    fix.bridge.set_custom_event_sink([&router, &scene](element::ElementSceneHost&, ui::Node&,
                                                       const element::EmittedEvent& event) {
        g_sink_log.push_back(router.captured(5) == scene.child ? "sink-captured:" + event.name
                                                               : "sink-free:" + event.name);
    });
    std::vector<std::string> order;
    created->log = &order;
    int parent_hits = 0;
    expect(scene.root.bind_event(ui::EventType::PointerDown, &user_binding, &parent_hits),
           "parent binding installed");
    created->capture_on_event = {5};
    created->emit_on_event = {emit("ping", {})};
    created->next_result = element::EventResult::HandledAndStop;
    expect(dispatch_to_child(scene, ui::EventType::PointerDown), "down dispatched");
    expect(g_sink_log.size() == 1 && g_sink_log[0] == "sink-captured:ping",
           "capture was applied before the sink ran");
    expect(parent_hits == 0, "HandledAndStop stopped the bubble before the parent binding");
    expect(order.size() == 1 && order[0] == "element", "on_event ran first");
    expect(fix.bridge.detach(*scene.child).has_value(), "detach ok");
}

void test_sink_detach_mid_delivery() {
    note_case("a sink that detaches the node stops delivery cleanly, counting nothing extra");
    InputFixture fix;
    Scene scene;
    expect(fix.register_pad(*scene.child).has_value(), "register ok");
    InputElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    if (created == nullptr) {
        return;
    }
    fix.bridge.set_custom_event_sink(
        [&fix, &scene](element::ElementSceneHost&, ui::Node&, const element::EmittedEvent&) {
            const auto detached = fix.bridge.detach(*scene.child);
            (void)detached.has_value();
        });
    created->emit_on_event = {emit("ping", {}), emit("ping", {}), emit("ping", {})};
    expect(dispatch_to_child(scene, ui::EventType::PointerDown), "down dispatched");
    // The sink's detach was requested mid-thunk, so it deferred: the entry still resolves
    // (delivery has stopped - the remaining emissions were neither delivered nor counted),
    // and the completion lands at the next input thunk entry (spec §8).
    expect(fix.bridge.hosts(*scene.child),
           "mid-thunk detach deferred (entry alive until the next thunk entry)");
    expect(fix.bridge.dropped_events(*scene.child) == 0,
           "remaining emissions stopped silently (neither delivered nor counted)");
    // The node's own queue cannot complete inside its live binding loop; the embedding loop
    // completes it after dispatch (the app-host tick call of a later slice).
    fix.bridge.complete_pending_detaches();
    expect(!fix.bridge.hosts(*scene.child), "the deferred detach completed after dispatch");
    expect(scene.child->event_bindings().empty(),
           "the deferred detach uninstalled the forwardings");

    // Re-registering starts a fresh entry with a fresh counter.
    created = fix.last_created();
    expect(created != nullptr, "fresh instance after re-register");
    expect(fix.register_pad(*scene.child).has_value(), "re-register ok");
    created = fix.last_created();
    expect(created != nullptr, "re-registered instance");
    expect(fix.bridge.dropped_events(*scene.child) == 0, "fresh entry counts from zero");
    expect(fix.bridge.detach(*scene.child).has_value(), "detach ok");
}

} // namespace

int main() {
    test_valid_delivery_in_order();
    test_invalid_emissions_drop_and_count();
    test_no_sink_counts();
    test_sink_ordering_vs_stop_and_capture();
    test_sink_detach_mid_delivery();
    return g_failures == 0 ? 0 : 1;
}
