#include "custom_element_scene_test_support.hpp"

namespace {

using namespace custom_element_scene_test;

void test_concurrent_nodes() {
    note_case("concurrent nodes do not share state");
    Fixture fix;
    ui::Node first(12);
    ui::Node second(13);
    set_box(first, 100.0f, 100.0f);
    set_box(second, 300.0f, 50.0f);
    expect(fix.bridge.register_element(first, fix.registry, fix.gauge, gauge_props(0.1),
                                       fix.frame())
               .has_value(),
           "first register ok");
    RecordingElement* first_element = fix.last_created();
    expect(fix.bridge.register_element(second, fix.registry, fix.meter, gauge_props(0.9),
                                       fix.frame())
               .has_value(),
           "second register ok");
    RecordingElement* second_element = fix.last_created();
    expect(first_element != nullptr && second_element != nullptr &&
               first_element != second_element,
           "two distinct instances");
    expect(fix.bridge.size() == 2, "two entries");
    expect(fix.bridge.update(first, gauge_props(0.2), fix.frame()).has_value(),
           "first update ok");
    expect(fix.bridge.resize(second, 1.0f).has_value(), "second resize ok");
    if (first_element != nullptr) {
        expect(first_element->last_update.logical_size.width == 100,
               "first kept its own box");
        expect(first_element->resizes.empty(), "first saw no resize from second");
    }
    if (second_element != nullptr) {
        expect(second_element->resizes.size() == 1 &&
                   second_element->resizes.back().width == 300,
               "second resized to its own box");
    }
    expect(fix.bridge.detach(first).has_value(), "detach first ok");
    expect(fix.bridge.hosts(second), "second still hosted");
    expect(fix.bridge.detach(second).has_value(), "detach second ok");
}

// --- Snapshot -------------------------------------------------------------------

void test_snapshot_surface() {
    note_case("snapshot per node reuses CustomElementSnapshot");
    Fixture fix;
    ui::Node node(14);
    set_box(node, 80.0f, 80.0f);
    expect(fix.bridge.register_element(node, fix.registry, fix.gauge, gauge_props(0.5),
                                       fix.frame())
               .has_value(),
           "register ok");
    const auto snap = fix.bridge.snapshot(node);
    expect(snap.element_id == "Gauge", "snapshot id");
    expect(snap.state == element::ElementState::Attached, "snapshot state attached");
}

void test_register_forwards_props() {
    note_case("register delivers initial props as update");
    Fixture fix;
    ui::Node node(15);
    set_box(node, 64.0f, 64.0f);
    expect(fix.bridge.register_element(node, fix.registry, fix.gauge, gauge_props(0.33),
                                       fix.frame())
               .has_value(),
           "register ok");
    RecordingElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    if (created == nullptr) {
        return;
    }
    expect(created->last_update.props != nullptr, "initial update stamped props");
    if (created->last_update.props != nullptr) {
        expect(near(created->last_update.props->get_float("intensity"), 0.33),
               "initial props forwarded");
    }
}

} // namespace

int main() {
    test_concurrent_nodes();
    test_snapshot_surface();
    test_register_forwards_props();
    return g_failures == 0 ? 0 : 1;
}
