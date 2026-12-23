// SPDX-License-Identifier: MIT
//
// CustomElement from TSX, end to end (issue #1432 slices 6/7). `ElementPage.g.hpp` is generated at
// build time by codegen_custom_element_tsx_emit from a page with a manifest-backed
// `<CustomElement element="Gauge" ...>`; this test builds the generated base, checks the node has
// the CustomElement kind and manifest id metadata, mounts it through `ElementSceneHost` with the
// generated prop bag, routes a custom event and a generic pointer input through the installed
// sinks, and checks state-driven prop updates reach the element and teardown detaches it.

#include "ElementPage.hpp"
#include "tessera/element/custom_element.hpp"
#include "tessera/element/manifest.hpp"
#include "tessera/element/property_bag.hpp"
#include "tessera/element/registry.hpp"
#include "tessera/element/scene/element_scene_host.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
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

const ui::Node* find_class(const ui::Node& node, std::string_view name) {
    if (node.class_name() == name) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (const ui::Node* found = find_class(*child, name); found != nullptr) {
            return found;
        }
    }
    return nullptr;
}

int g_detaches = 0;

class GaugeElement final : public element::CustomElement {
public:
    int attaches = 0;
    int updates = 0;
    int resizes = 0;
    int events = 0;
    int part_value = 0;
    bool emit_select = false;
    int emitted_id = 0;
    double value = -1.0;
    std::string label;
    element::Vec4Value tint{};
    element::Vec2Value origin{};
    element::FrameInfo last_frame{};
    float last_scale = 0.0f;
    tessera::rendering::rhi::Extent2D last_resize{};

    std::expected<void, ui::boundary::Error> on_attach(element::CustomElementContext&) override {
        ++attaches;
        return {};
    }

    std::expected<void, ui::boundary::Error>
    on_update(const element::CustomElementUpdate& update) override {
        ++updates;
        value = update.props->get_float("value");
        label = update.props->get_string("label");
        tint = update.props->get_color("tint");
        origin = update.props->get_vec2("origin");
        last_frame = update.frame;
        last_scale = update.scale;
        return {};
    }

    std::expected<void, ui::boundary::Error>
    on_resize(tessera::rendering::rhi::Extent2D pixel_size) override {
        ++resizes;
        last_resize = pixel_size;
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
        ++g_detaches;
    }

    std::uint32_t hit_test_part(float, float) const override {
        return static_cast<std::uint32_t>(part_value);
    }
};

std::vector<GaugeElement*> g_created;

std::unique_ptr<element::CustomElement> make_gauge() {
    auto created = std::make_unique<GaugeElement>();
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

bool near(float left, float right) {
    return std::fabs(left - right) < 1e-4f;
}

} // namespace

int main() {
    demo::ElementPage page;
    ui::Node root(1);
    root.set_bounds({0.0f, 0.0f, 200.0f, 100.0f});
    page.build(root);
    const ui::Node* gauge = find_class(root, "gauge-box");
    check(gauge != nullptr, "codegen built the CustomElement node");
    if (gauge == nullptr) {
        return 1;
    }
    check(gauge->element_kind() == ui::ElementKind::CustomElement,
          "the node has the CustomElement element kind");
    check(gauge->custom_element_id() == "Gauge", "the manifest id lives on the node");
    bool aria_label = false;
    for (const auto& attribute : gauge->aria_attributes()) {
        if (attribute.name == "aria-label" && attribute.value == "Gauge view") {
            aria_label = true;
        }
    }
    check(aria_label, "common aria-label metadata was emitted");
    ui::Node* gauge_node = const_cast<ui::Node*>(gauge);
    gauge_node->set_bounds({0.0f, 0.0f, 200.0f, 100.0f});

    // Mount: the generated prop bag carries only manifest props, with typed values.
    element::ElementRegistry registry;
    check(registry.register_element("Gauge", &make_gauge), "registry accepts the Gauge factory");
    g_created.clear();
    g_detaches = 0;
    std::vector<element::ElementManifest> manifests{gauge_manifest()};
    element::ElementSceneHost host;
    const element::FrameInfo frame{
        .now_seconds = 1.5, .frame_index = 3, .refresh_hz = 60.0f, .scale = 1.0f};
    check(page.mount_elements(host, registry, manifests, frame), "mount_elements succeeds");
    check(page.elements_host() == &host, "the generated base remembers the host");
    check(host.has_custom_event_sink() && host.has_input_event_sink(),
          "the generated base installed both sinks");
    check(host.hosts(*gauge) && host.size() == 1, "the gauge node is hosted");
    const element::CustomElementSnapshot mounted_snapshot = host.snapshot(*gauge);
    check(mounted_snapshot.element_id == "Gauge" &&
              mounted_snapshot.state == element::ElementState::Attached,
          "the headless snapshot names the mounted generated element");
    check(host.input_installed(*gauge) == 4, "the four pointer forwarding bindings are installed");
    GaugeElement* created = g_created.empty() ? nullptr : g_created.back();
    check(created != nullptr, "the factory created the element instance");
    if (created != nullptr) {
        check(created->attaches == 1 && created->updates >= 1, "attach and initial update ran");
        check(created->value == 0.0, "the state-backed value prop starts at count 0");
        check(created->label == "Hero", "the string prop arrived");
        check(near(created->tint[0], 0x4c / 255.0f) && near(created->tint[1], 0xc9 / 255.0f) &&
                  near(created->tint[2], 0xf0 / 255.0f) && near(created->tint[3], 1.0f),
              "the color prop parsed #4cc9f0 to RGBA");
        check(near(created->origin[0], 1.0f) && near(created->origin[1], 2.0f),
              "the vec2 prop converted its array literal");
        check(created->last_frame.frame_index == 3 && near(created->last_scale, 1.0f),
              "the mount frame facts reached the element");
        check(created->resizes >= 1, "the mount forwarded an initial resize");
    }

    // State-driven prop update: apply_state() re-sends the bag through sync_elements().
    page.set_count(5);
    page.update();
    if (created != nullptr) {
        check(created->value == 5.0, "set_count and update reached the element prop bag");
    }

    // Sink routing: the element emits `select` and the bridge invokes the generated custom-event
    // adapter; the generic onPointer handler receives partId from the same forwarded event.
    if (created != nullptr) {
        created->part_value = 33;
        created->emit_select = true;
        created->emitted_id = 7;
        ui::Event pointer;
        pointer.type = ui::EventType::PointerDown;
        pointer.x = 12.0f;
        pointer.y = 10.0f;
        (void)ui::dispatch_event_to(*gauge_node, pointer);
        check(created->events >= 1, "the pointer event reached on_event");
        check(host.snapshot(*gauge).last_event == "select",
              "the snapshot records the emitted select event");
        check(page.count() == 7, "the custom event payload record reached the select handler");
        check(page.part() == 33, "the generic input ElementEvent record reached onPointer");
        page.flush_update();
        check(created->value == 7.0, "the custom-event state change synced to the element props");
    }

    // update_elements forwards new frame facts and a changed pixel scale.
    const element::FrameInfo next{
        .now_seconds = 2.0, .frame_index = 4, .refresh_hz = 60.0f, .scale = 2.0f};
    page.update_elements(next);
    if (created != nullptr) {
        check(created->last_frame.frame_index == 4 && near(created->last_scale, 2.0f),
              "update_elements forwarded the new frame facts");
        check(created->last_resize.width == 400 && created->last_resize.height == 200,
              "update_elements forwarded the scaled pixel extent");
    }

    // unmount_elements detaches before the node dies, clears the sinks and is idempotent.
    page.unmount_elements();
    check(!host.has_custom_event_sink() && !host.has_input_event_sink(),
          "unmount clears both sinks");
    check(host.size() == 0 && page.elements_host() == nullptr,
          "unmount detaches the element and forgets the host");
    // The host destroyed the instance, so the count lives outside it.
    check(created == nullptr || g_detaches == 1, "on_detach ran exactly once");
    page.unmount_elements();
    if (failures != 0) {
        tessera::testing::err() << "codegen_custom_element_tsx: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "codegen_custom_element_tsx: ok\n";
    return 0;
}
