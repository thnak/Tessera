// SPDX-License-Identifier: MIT
//
// Dynamic `<CustomElement>` sites from TSX end to end (issue #1432): a conditional-branch
// CustomElement and a keyed-list CustomElement (prop expressions reading the loop item and index)
// mount, update, park/unpark and detach through the generated base's mount_elements /
// update_elements / sync_elements / unmount_elements. The generated header is produced at build
// time by codegen_custom_element_dynamic_emit.

#include "DynamicPage.hpp"
#include "tessera/element/custom_element.hpp"
#include "tessera/element/manifest.hpp"
#include "tessera/element/scene/element_scene_host.hpp"
#include "tessera/element/snapshot.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cmath>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace element = tessera::element;
namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

void collect_class(const ui::Node& node, std::string_view name, std::vector<ui::Node*>& out) {
    if (node.class_name() == name) {
        out.push_back(const_cast<ui::Node*>(&node));
    }
    for (const auto& child : node.children()) {
        if (child != nullptr) {
            collect_class(*child, name, out);
        }
    }
}

std::string snapshot_field(const element::CustomElementSnapshot& snapshot, std::string_view name) {
    for (const element::SnapshotField& field : snapshot.fields) {
        if (field.name == name) {
            return field.text;
        }
    }
    return {};
}

class GaugeElement final : public element::CustomElement {
public:
    int attaches = 0;
    int updates = 0;
    int* detaches = nullptr; // a g_detaches slot: the host destroys the instance on detach
    int events = 0;
    int part_value = 0;
    bool emit_select = false;
    int emitted_id = 0;
    double value = -1.0;
    std::string label;

    std::expected<void, ui::boundary::Error> on_attach(element::CustomElementContext&) override {
        ++attaches;
        return {};
    }

    std::expected<void, ui::boundary::Error>
    on_update(const element::CustomElementUpdate& update) override {
        ++updates;
        value = update.props->get_float("value");
        label = update.props->get_string("label");
        return {};
    }

    std::expected<void, ui::boundary::Error> on_resize(tessera::rendering::rhi::Extent2D) override {
        return {};
    }

    element::EventResult on_event(const element::ElementEvent& event,
                                  element::CustomEventDispatch& dispatch) override {
        ++events;
        if (emit_select && event.event.type == ui::InputEventType::PointerDown) {
            dispatch.emit("select", {element::PropertyValue::integer(emitted_id)});
            return element::EventResult::Handled;
        }
        return element::EventResult::Ignored;
    }

    std::expected<void, ui::boundary::Error>
    on_render(element::CustomElementRenderContext&) override {
        return {};
    }

    void on_detach() override {
        ++*detaches;
    }

    std::uint32_t hit_test_part(float, float) const override {
        return static_cast<std::uint32_t>(part_value);
    }

    element::CustomElementSnapshot snapshot() const override {
        element::CustomElementSnapshot snap;
        snap.element_id = "Gauge";
        snap.fields.push_back(
            {"state.value", "float",
             element::snapshot_value_text(element::PropertyValue::floating(value))});
        snap.fields.push_back({"state.label", "string", label});
        return snap;
    }
};

std::vector<GaugeElement*> g_created;
std::deque<int> g_detaches; // one per created element, address-stable

std::unique_ptr<element::CustomElement> make_gauge() {
    auto created = std::make_unique<GaugeElement>();
    created->detaches = &g_detaches.emplace_back(0);
    g_created.push_back(created.get());
    return created;
}

element::ElementManifest gauge_manifest() {
    element::ElementManifest manifest;
    manifest.id = "Gauge";
    manifest.cpp_class = "app::Gauge";
    manifest.source = "ui/elements/Gauge.cpp";
    manifest.props = {
        {"value", element::PropType::Float, std::nullopt, std::nullopt, std::nullopt},
        {"label", element::PropType::String, element::PropertyValue::text("default"), std::nullopt,
         std::nullopt},
        {"tint", element::PropType::Color,
         element::PropertyValue::color(element::Vec4Value{0.0f, 0.0f, 0.0f, 1.0f}), std::nullopt,
         std::nullopt},
        {"origin", element::PropType::Vec2,
         element::PropertyValue::vec2(element::Vec2Value{0.0f, 0.0f}), std::nullopt, std::nullopt},
    };
    manifest.events = {{"select", {{"id", element::PropType::Int, false}}}};
    manifest.input = {element::InputKind::Pointer};
    manifest.shaders = {"gauge"};
    manifest.pipeline_shader = "gauge";
    manifest.pipeline_topology = "triangle_list";
    return manifest;
}

GaugeElement* instance_of(element::ElementSceneHost& host, const ui::Node& node) {
    return static_cast<GaugeElement*>(host.element(const_cast<ui::Node&>(node)));
}

} // namespace

int main() {
    demo::DynamicPage page;
    ui::Node root(1);
    root.set_bounds({0.0f, 0.0f, 300.0f, 200.0f});
    page.build(root);
    page.mount();

    element::ElementRegistry registry;
    check(registry.register_element("Gauge", &make_gauge), "registry accepts the Gauge factory");
    g_created.clear();
    g_detaches.clear();
    std::vector<element::ElementManifest> manifests{gauge_manifest()};
    element::ElementSceneHost host;
    const element::FrameInfo frame{
        .now_seconds = 1.0, .frame_index = 2, .refresh_hz = 60.0f, .scale = 1.0f};
    check(page.mount_elements(host, registry, manifests, frame), "mount_elements succeeds");

    std::vector<ui::Node*> cond_nodes;
    collect_class(root, "cond-gauge", cond_nodes);
    std::vector<ui::Node*> row_nodes;
    collect_class(root, "row-gauge", row_nodes);
    std::vector<ui::Node*> extra_nodes;
    collect_class(root, "row-extra", extra_nodes);
    check(cond_nodes.size() == 1, "the conditional CustomElement node is attached");
    check(row_nodes.size() == 2, "the two list rows built CustomElement nodes");
    check(extra_nodes.size() == 2, "each list row built its conditional CustomElement node");
    if (cond_nodes.size() != 1 || row_nodes.size() != 2 || extra_nodes.size() != 2) {
        return 1;
    }
    ui::Node* cond = cond_nodes[0];
    ui::Node* row_a = row_nodes[0];
    ui::Node* row_b = row_nodes[1];
    ui::Node* extra_a = extra_nodes[0];
    ui::Node* extra_b = extra_nodes[1];
    check(host.hosts(*cond) && host.hosts(*row_a) && host.hosts(*row_b) && host.hosts(*extra_a) &&
              host.hosts(*extra_b),
          "all five dynamic sites are hosted");
    check(host.size() == 5, "mount_elements mounted the conditional and all list-item sites");
    const element::CustomElementSnapshot cond_snap = host.snapshot(*cond);
    check(cond_snap.state == element::ElementState::Attached,
          "the conditional element is attached");
    check(snapshot_field(host.snapshot(*row_a), "state.label") == "a" &&
              snapshot_field(host.snapshot(*row_b), "state.label") == "b",
          "list items receive their loop-item label prop");
    const element::CustomElementSnapshot row_snap = host.snapshot(*row_a);
    check(row_snap.element_id == "Gauge", "the list item's snapshot names the element");
    GaugeElement* const cond_instance = instance_of(host, *cond);
    GaugeElement* const row_a_instance = instance_of(host, *row_a);
    GaugeElement* const row_b_instance = instance_of(host, *row_b);
    GaugeElement* const extra_a_instance = instance_of(host, *extra_a);
    GaugeElement* const extra_b_instance = instance_of(host, *extra_b);
    check(cond_instance != nullptr && row_a_instance != nullptr && row_b_instance != nullptr &&
              extra_a_instance != nullptr && extra_b_instance != nullptr &&
              cond_instance != row_a_instance && row_a_instance != row_b_instance &&
              extra_a_instance != row_a_instance && extra_a_instance != extra_b_instance,
          "each dynamic site owns a distinct element instance");

    // State-driven prop update reaches the conditional and every list item through sync_elements.
    page.set_count(6);
    page.update();
    check(snapshot_field(host.snapshot(*cond), "state.value") == "6",
          "the conditional element received the state-driven prop");
    check(snapshot_field(host.snapshot(*row_a), "state.value") == "6" &&
              snapshot_field(host.snapshot(*row_b), "state.value") == "6",
          "every list item received the state-driven prop");

    // Conditional branch hide parks the element (keeps the instance), show unparks it.
    const ui::Node* cond_ptr = cond;
    const int cond_updates = cond_instance->updates;
    page.set_visible(false);
    page.update();
    check(host.hosts(*cond_ptr), "the hidden conditional branch keeps its hosted element");
    check(host.snapshot(*cond_ptr).state == element::ElementState::Parked,
          "the hidden conditional element is parked");
    check(instance_of(host, *cond_ptr) == cond_instance,
          "hiding the branch does not rebuild the element instance");
    check(host.snapshot(*extra_a).state == element::ElementState::Parked &&
              host.snapshot(*extra_b).state == element::ElementState::Parked,
          "the hidden conditional element inside each list row is parked");
    page.set_visible(true);
    page.update();
    check(host.snapshot(*cond_ptr).state == element::ElementState::Attached,
          "showing the conditional branch unparks the same instance");
    check(instance_of(host, *cond_ptr) == cond_instance && cond_instance->updates > cond_updates,
          "the shown branch updates the preserved instance");
    check(host.snapshot(*extra_a).state == element::ElementState::Attached &&
              host.snapshot(*extra_b).state == element::ElementState::Attached &&
              instance_of(host, *extra_a) == extra_a_instance &&
              instance_of(host, *extra_b) == extra_b_instance,
          "the list-row conditionals unpark their preserved instances");

    // Keyed reorder keeps the row nodes (and their element instances) with their keys.
    page.set_rows(std::vector<std::string>{"b", "a"});
    page.update();
    std::vector<ui::Node*> reordered;
    collect_class(root, "row-gauge", reordered);
    check(reordered.size() == 2, "the reordered list still has two rows");
    if (reordered.size() == 2) {
        check(reordered[0] == row_b && reordered[1] == row_a,
              "a keyed reorder reuses the same row nodes");
        check(snapshot_field(host.snapshot(*reordered[0]), "state.label") == "b" &&
                  snapshot_field(host.snapshot(*reordered[1]), "state.label") == "a",
              "the reordered rows carry their keyed labels");
        check(instance_of(host, *reordered[0]) == row_b_instance &&
                  instance_of(host, *reordered[1]) == row_a_instance,
              "the keyed rows keep their element instances");
    }

    // A removed row parks its element; the key's return revives the same instance.
    page.set_rows(std::vector<std::string>{"b"});
    page.update();
    check(host.hosts(*row_a), "the removed keyed row keeps its parked element");
    check(host.snapshot(*row_a).state == element::ElementState::Parked,
          "the removed keyed row's element is parked");
    page.set_rows(std::vector<std::string>{"b", "a"});
    page.update();
    std::vector<ui::Node*> revived;
    collect_class(root, "row-gauge", revived);
    check(revived.size() == 2 && revived[1] == row_a, "returning key revives the parked row node");
    if (revived.size() == 2) {
        check(host.snapshot(*revived[1]).state == element::ElementState::Attached,
              "the revived row unparks its element");
        check(instance_of(host, *revived[1]) == row_a_instance,
              "the revived keyed row keeps its original element instance");
    }

    // A custom event emitted by a list item's element reaches its generated handler.
    page.set_rows(std::vector<std::string>{"a", "b"});
    page.update();
    std::vector<ui::Node*> current;
    collect_class(root, "row-gauge", current);
    if (current.size() == 2) {
        GaugeElement* gauge_b = instance_of(host, *current[1]);
        check(gauge_b != nullptr, "the second list row has its element");
        if (gauge_b != nullptr) {
            gauge_b->emit_select = true;
            gauge_b->emitted_id = 21;
            gauge_b->part_value = 5;
            ui::Event pointer;
            pointer.type = ui::EventType::PointerDown;
            pointer.x = 20.0f;
            pointer.y = 20.0f;
            (void)ui::dispatch_event_to(*current[1], pointer);
            check(page.selected() == 22,
                  "the list row's custom event reached its handler with the loop index capture");
            check(page.part() == 6,
                  "the list row's generic input event reached its handler with the loop capture");
        }
    }

    // Hide the conditionals and park a row while its conditional child is detached; the parked
    // row's guard must still detach the element under the detached branch.
    page.set_visible(false);
    page.set_rows(std::vector<std::string>{"b"});
    page.update();
    check(host.snapshot(*extra_a).state == element::ElementState::Parked,
          "the parked row's hidden conditional element is parked");

    // unmount_elements detaches every live and parked element and clears the sinks.
    page.unmount_elements();
    check(host.size() == 0, "unmount_elements detaches every dynamic element");
    check(!host.has_custom_event_sink() && !host.has_input_event_sink(),
          "unmount_elements clears both sinks");
    check(page.elements_host() == nullptr, "unmount_elements forgets the host");
    int detached = 0;
    for (const int count : g_detaches) {
        if (count == 1) {
            ++detached;
        }
    }
    check(detached == 5, "each dynamic element ran on_detach exactly once");
    page.unmount_elements();
    if (failures != 0) {
        tessera::testing::err() << "codegen_custom_element_dynamic: " << failures
                                << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "codegen_custom_element_dynamic: ok\n";
    return 0;
}
