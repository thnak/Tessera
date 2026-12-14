// SPDX-License-Identifier: MIT
//
// Custom-element scene bridge (issue #1432 slice 2): ElementSceneHost attach/update/resize/
// detach over real scene nodes (spec sections 5, 9). The contract under test: one instance per
// node, kind stamped CustomElement, box/visible/focus forwarded from node facts, resize only on
// pixel-extent change, keyed re-attach on manifest-id change, detach exactly once, parked and
// disabled suppression, nullptr lookup for plain nodes, per-node independence. Recording test
// double; frame facts from FakeContext's ManualClock; no GPU, no window, no wall clock.

#include "custom_element_test_support.hpp"
#include "tessera/element/custom_element.hpp"
#include "tessera/element/element_host.hpp"
#include "tessera/element/property_bag.hpp"
#include "tessera/element/registry.hpp"
#include "tessera/element/scene/element_scene_host.hpp"
#include "tessera/element/testing/fake_context.hpp"
#include "tessera/rendering/rhi/types.hpp"
#include "tessera/ui/dirty.hpp"
#include "tessera/ui/scene/element_kind.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

namespace element = tessera::element;
namespace ui = tessera::ui;
using namespace custom_element_test;

bool near(double a, double b) {
    return std::fabs(a - b) < 1e-9;
}

// The bridge slice's manifest: one float prop with a default, one string, so sparse bags validate.
element::ElementManifest gauge_manifest() {
    element::ElementManifest manifest;
    manifest.id = "Gauge";
    manifest.cpp_class = "app::Gauge";
    manifest.source = "ui/elements/Gauge.cpp";
    manifest.props = {
        {"intensity", element::PropType::Float, element::PropertyValue::floating(0.8), 0.0, 1.0},
        {"label", element::PropType::String, element::PropertyValue::text("main"), std::nullopt,
         std::nullopt},
    };
    manifest.shaders = {"gauge"};
    manifest.pipeline_shader = "gauge";
    manifest.pipeline_topology = "triangle_list";
    return manifest;
}

element::ElementManifest meter_manifest() {
    element::ElementManifest manifest = gauge_manifest();
    manifest.id = "Meter";
    manifest.cpp_class = "app::Meter";
    manifest.source = "ui/elements/Meter.cpp";
    return manifest;
}

// A recording element: logs every virtual call; `throw_update` arms the dispose path.
class RecordingElement final : public element::CustomElement {
public:
    std::vector<std::string>* log = nullptr;
    bool throw_update = false;
    std::string attached_id;
    element::CustomElementUpdate last_update{};
    std::vector<tessera::rendering::rhi::Extent2D> resizes;

    std::expected<void, tessera::ui::boundary::Error>
    on_attach(element::CustomElementContext& context) override {
        attached_id = context.manifest().id;
        if (log != nullptr) {
            log->push_back("attach:" + attached_id);
        }
        return {};
    }

    std::expected<void, tessera::ui::boundary::Error>
    on_update(const element::CustomElementUpdate& update) override {
        if (log != nullptr) {
            log->push_back("update");
        }
        if (throw_update) {
            throw std::runtime_error("update boom");
        }
        last_update = update;
        return {};
    }

    std::expected<void, tessera::ui::boundary::Error>
    on_resize(tessera::rendering::rhi::Extent2D pixel_size) override {
        if (log != nullptr) {
            log->push_back("resize:" + std::to_string(pixel_size.width) + "x" +
                           std::to_string(pixel_size.height));
        }
        resizes.push_back(pixel_size);
        return {};
    }

    element::EventResult on_event(const element::ElementEvent&,
                                  element::CustomEventDispatch&) override {
        return element::EventResult::Ignored;
    }

    void on_detach() override {
        if (log != nullptr) {
            log->push_back("detach:" + attached_id);
        }
    }
};

std::vector<RecordingElement*> g_created;

std::unique_ptr<element::CustomElement> make_recording() {
    auto element_ptr = std::make_unique<RecordingElement>();
    g_created.push_back(element_ptr.get());
    return element_ptr;
}

element::PropertyBag gauge_props(double intensity) {
    element::PropertyBag bag;
    bag.set_float("intensity", intensity);
    return bag;
}

struct Fixture {
    element::ElementRegistry registry;
    element::ElementManifest gauge = gauge_manifest();
    element::ElementManifest meter = meter_manifest();
    element::testing::FakeContext fake{gauge};
    element::ElementSceneHost bridge;

    Fixture() {
        registry.register_element("Gauge", &make_recording);
        registry.register_element("Meter", &make_recording);
        g_created.clear();
    }

    [[nodiscard]] element::FrameInfo frame() {
        return fake.frame();
    }
    [[nodiscard]] RecordingElement* last_created() {
        return g_created.empty() ? nullptr : g_created.back();
    }
};

void set_box(ui::Node& node, float width, float height) {
    node.set_bounds({0.0f, 0.0f, width, height});
}

std::size_t occurrences(const std::vector<std::string>& log, const std::string& needle) {
    std::size_t hits = 0;
    for (const auto& entry : log) {
        if (entry.rfind(needle, 0) == 0) {
            ++hits;
        }
    }
    return hits;
}

bool counted(const std::vector<std::string>& log, const std::string& needle) {
    return occurrences(log, needle) == 1;
}

// --- Register -------------------------------------------------------------------

void test_register_attach() {
    note_case("register attaches and stamps kind");
    Fixture fix;
    std::vector<std::string> log;
    ui::Node node(1);
    set_box(node, 200.0f, 100.0f);
    const auto registered = fix.bridge.register_element(
        node, fix.registry, fix.gauge, gauge_props(0.5), fix.frame());
    expect(registered.has_value(), "register succeeds");
    expect(fix.bridge.hosts(node), "node hosted after register");
    expect(fix.bridge.size() == 1, "one entry after register");
    expect(node.element_kind() == ui::ElementKind::CustomElement, "kind stamped CustomElement");
    expect(node.element_kind().name() == "CustomElement", "kind name is the builtin spelling");
    RecordingElement* created = fix.last_created();
    expect(created != nullptr, "factory created an instance");
    if (created != nullptr) {
        created->log = &log;
        expect(created->attached_id == "Gauge", "on_attach saw the manifest id");
    }
    expect(fix.bridge.element(node) == created, "element lookup returns the instance");
    expect(fix.bridge.element_host(node) != nullptr, "host lookup non-null");
    expect((node.dirty() & ui::Dirty::Paint) != ui::Dirty::Clean, "register marks paint dirty");

    ui::Node plain(2);
    expect(fix.bridge.element(plain) == nullptr, "plain node element is null");
    expect(fix.bridge.element_host(plain) == nullptr, "plain node host is null");
    expect(!fix.bridge.hosts(plain), "plain node not hosted");
    const auto plain_snap = fix.bridge.snapshot(plain);
    expect(plain_snap.element_id.empty() && plain_snap.state == element::ElementState::Detached,
           "plain node snapshot is detached-empty");

    expect(fix.bridge.detach(node).has_value(), "explicit detach succeeds");
    expect(counted(log, "detach:Gauge"), "on_detach ran exactly once at detach");
}

void test_register_unknown_id() {
    note_case("register unknown id fails clean");
    Fixture fix;
    ui::Node node(3);
    set_box(node, 10.0f, 10.0f);
    element::ElementManifest missing = gauge_manifest();
    missing.id = "Nope";
    const auto registered = fix.bridge.register_element(node, fix.registry, missing,
                                                        gauge_props(0.5), fix.frame());
    expect(!registered.has_value(), "unknown id rejected");
    expect(registered.error().code == "TESSERA_ELEMENT_UNKNOWN_ID", "unknown-id code");
    expect(!fix.bridge.hosts(node), "failed register hosts nothing");
    expect(node.element_kind().empty(), "failed register does not stamp the kind");
}

// --- Update ---------------------------------------------------------------------

void test_update_forwards_facts() {
    note_case("update forwards box, scale, visible, focused");
    Fixture fix;
    ui::Node node(4);
    set_box(node, 320.0f, 240.0f);
    expect(fix.bridge.register_element(node, fix.registry, fix.gauge, gauge_props(0.25),
                                       fix.frame())
               .has_value(),
           "register ok");
    RecordingElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    if (created == nullptr) {
        return;
    }
    node.set_pseudo_state(ui::style::PseudoState::Focus);
    const auto updated = fix.bridge.update(node, gauge_props(0.75), fix.frame());
    expect(updated.has_value(), "update succeeds");
    expect(created->last_update.logical_size.width == 320, "logical width from border box");
    expect(created->last_update.logical_size.height == 240, "logical height from border box");
    expect(near(created->last_update.scale, 1.0), "scale from frame info");
    expect(created->last_update.visible, "visible true for a rendered node");
    expect(created->last_update.focused, "focused from the :focus bit");
    expect(created->last_update.props != nullptr, "props stamped");
    if (created->last_update.props != nullptr) {
        expect(near(created->last_update.props->get_float("intensity"), 0.75),
               "prop value forwarded");
    }
    node.set_visible(false);
    expect(fix.bridge.update(node, gauge_props(0.75), fix.frame()).has_value(),
           "update while hidden still delivers");
    expect(!created->last_update.visible, "hidden node reports visible=false");
    node.set_visible(true);
    node.set_pseudo_state(ui::style::PseudoState::None);
    expect(fix.bridge.update(node, gauge_props(0.75), fix.frame()).has_value(),
           "update after blur delivers");
    expect(!created->last_update.focused, "blurred node reports focused=false");

    ui::Node plain(5);
    const auto no_element = fix.bridge.update(plain, gauge_props(0.5), fix.frame());
    expect(!no_element.has_value() &&
               no_element.error().code == "TESSERA_ELEMENT_SCENE_NO_ELEMENT",
           "update on a plain node is the scene no-element code");
}

// --- Resize ---------------------------------------------------------------------

void test_resize_only_on_change() {
    note_case("resize only on pixel-extent change, zero legal");
    Fixture fix;
    ui::Node node(6);
    set_box(node, 200.0f, 100.0f);
    expect(fix.bridge.register_element(node, fix.registry, fix.gauge, gauge_props(0.5),
                                       fix.frame())
               .has_value(),
           "register ok");
    RecordingElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    if (created == nullptr) {
        return;
    }
    expect(created->resizes.empty(), "register does not resize");
    expect(fix.bridge.resize(node, 2.0f).has_value(), "first resize delivers");
    expect(created->resizes.size() == 1, "one resize call");
    expect(created->resizes.back().width == 400 && created->resizes.back().height == 200,
           "pixel extent is logical x scale");
    expect(fix.bridge.resize(node, 2.0f).has_value(), "unchanged resize is a success no-op");
    expect(created->resizes.size() == 1, "no duplicate resize");
    set_box(node, 100.0f, 100.0f);
    expect(fix.bridge.resize(node, 2.0f).has_value(), "changed box delivers");
    expect(created->resizes.size() == 2 && created->resizes.back().width == 200,
           "new extent forwarded");
    set_box(node, 0.0f, 0.0f);
    expect(fix.bridge.resize(node, 2.0f).has_value(), "zero extent resize is legal");
    expect(created->resizes.size() == 3 && created->resizes.back().width == 0 &&
               created->resizes.back().height == 0,
           "zero extent forwarded");

    ui::Node plain(7);
    const auto no_element = fix.bridge.resize(plain, 1.0f);
    expect(!no_element.has_value() &&
               no_element.error().code == "TESSERA_ELEMENT_SCENE_NO_ELEMENT",
           "resize on a plain node is the scene no-element code");
}

// --- Keyed identity -------------------------------------------------------------

void test_keyed_reattach() {
    note_case("same id updates, different id re-attaches");
    Fixture fix;
    std::vector<std::string> log;
    ui::Node node(8);
    set_box(node, 120.0f, 80.0f);
    expect(fix.bridge.register_element(node, fix.registry, fix.gauge, gauge_props(0.5),
                                       fix.frame())
               .has_value(),
           "register Gauge ok");
    RecordingElement* gauge_instance = fix.last_created();
    expect(gauge_instance != nullptr, "Gauge instance created");
    if (gauge_instance == nullptr) {
        return;
    }
    gauge_instance->log = &log;
    expect(fix.bridge.register_element(node, fix.registry, fix.gauge, gauge_props(0.6),
                                       fix.frame())
               .has_value(),
           "same-id register is an update");
    expect(fix.last_created() == gauge_instance, "same id keeps the instance");
    expect(counted(log, "update"), "same id delivered one update");
    expect(log.empty() || log.front() != "detach:Gauge", "same id did not detach");
    expect(fix.bridge.size() == 1, "still one entry");

    const std::size_t created_before = g_created.size();
    expect(fix.bridge.register_element(node, fix.registry, fix.meter, gauge_props(0.2),
                                       fix.frame())
               .has_value(),
           "different-id register re-attaches");
    RecordingElement* meter_instance = fix.last_created();
    // The Gauge instance was freed by the detach, so its address may be reused: identity is
    // proven by the factory count and the new instance's own attach record, never by comparing
    // a dangling pointer.
    expect(g_created.size() == created_before + 1, "different id ran the factory again");
    expect(meter_instance != nullptr && meter_instance->attached_id == "Meter",
           "different id made a new Meter instance");
    expect(counted(log, "detach:Gauge"), "old instance detached exactly once");
    expect(fix.bridge.size() == 1, "re-attach keeps one entry");
    expect(fix.bridge.snapshot(node).element_id == "Meter", "snapshot names the new id");
    if (meter_instance != nullptr) {
        meter_instance->log = &log;
        expect(meter_instance->attached_id == "Meter", "new instance saw its manifest");
    }
    expect(fix.bridge.detach(node).has_value(), "detach of new instance ok");
    expect(counted(log, "detach:Meter"), "new instance detached exactly once");
}

// --- Detach / teardown ----------------------------------------------------------

void test_detach_exactly_once_and_teardown() {
    note_case("detach exactly once; node-first death is the caller's contract");
    Fixture fix;
    std::vector<std::string> log;
    ui::Node node(9);
    set_box(node, 50.0f, 50.0f);
    expect(fix.bridge.register_element(node, fix.registry, fix.gauge, gauge_props(0.5),
                                       fix.frame())
               .has_value(),
           "register ok");
    RecordingElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    if (created == nullptr) {
        return;
    }
    created->log = &log;
    expect(fix.bridge.detach(node).has_value(), "first detach ok");
    expect(fix.bridge.detach(node).has_value(), "second detach is an idempotent no-op");
    expect(counted(log, "detach:Gauge"), "on_detach ran exactly once");
    expect(!fix.bridge.hosts(node), "node unhosted after detach");

    // The dispose route: destroying the host first (whole-scene teardown) detaches without
    // touching the node, so a tree destroyed afterwards never dangles.
    ui::Node survivor(10);
    set_box(survivor, 40.0f, 40.0f);
    {
        element::ElementSceneHost scoped;
        expect(scoped.register_element(survivor, fix.registry, fix.gauge, gauge_props(0.5),
                                       fix.frame())
                   .has_value(),
               "scoped register ok");
        RecordingElement* scoped_element = fix.last_created();
        expect(scoped_element != nullptr, "scoped instance created");
        if (scoped_element != nullptr) {
            scoped_element->log = &log;
        }
    }
    // The shared log now holds two `detach:Gauge` entries (the explicit one above and the
    // host-destruction one) - one per instance, never two for the same instance.
    expect(occurrences(log, "detach:Gauge") == 2, "host destruction detached the scoped element");
    expect(fix.bridge.detach(node).has_value(), "final cleanup detach ok");
    expect(occurrences(log, "detach:Gauge") == 2, "no instance detached twice");
    // `survivor` outlives the host and is still a plain node: update answers no-element.
    const auto after = fix.bridge.update(survivor, gauge_props(0.5), fix.frame());
    expect(!after.has_value() && after.error().code == "TESSERA_ELEMENT_SCENE_NO_ELEMENT",
           "node outliving its host is a plain node");
}

// --- Park / disabled ------------------------------------------------------------

void test_park_and_disabled() {
    note_case("parked suppresses, disabled stays disabled");
    Fixture fix;
    std::vector<std::string> log;
    ui::Node node(11);
    set_box(node, 90.0f, 60.0f);
    expect(fix.bridge.register_element(node, fix.registry, fix.gauge, gauge_props(0.5),
                                       fix.frame())
               .has_value(),
           "register ok");
    RecordingElement* created = fix.last_created();
    expect(created != nullptr, "instance created");
    if (created == nullptr) {
        return;
    }
    created->log = &log;
    expect(fix.bridge.park(node).has_value(), "park ok");
    expect(fix.bridge.update(node, gauge_props(0.9), fix.frame()).has_value(),
           "parked update is a success no-op");
    expect(fix.bridge.resize(node, 3.0f).has_value(), "parked resize is a success no-op");
    expect(created->resizes.empty(), "parked resize delivered nothing");
    expect(fix.bridge.unpark(node).has_value(), "unpark ok");
    expect(fix.bridge.update(node, gauge_props(0.9), fix.frame()).has_value(),
           "unparked update delivers");

    created->throw_update = true;
    const auto boom = fix.bridge.update(node, gauge_props(0.9), fix.frame());
    expect(!boom.has_value() && boom.error().code == "TESSERA_ELEMENT_EXCEPTION",
           "throwing update surfaces the host exception code");
    created->throw_update = false;
    const auto again = fix.bridge.update(node, gauge_props(0.9), fix.frame());
    expect(!again.has_value() && again.error().code == "TESSERA_ELEMENT_DISABLED",
           "disabled element refuses further updates");
    const auto snap = fix.bridge.snapshot(node);
    expect(snap.state == element::ElementState::Disabled, "snapshot reports disabled");
    expect(fix.bridge.detach(node).has_value(), "detach of a disabled element ok");
    expect(counted(log, "detach:Gauge"), "disabled element detached exactly once");
}

// --- Independence ---------------------------------------------------------------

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
    test_register_attach();
    test_register_unknown_id();
    test_update_forwards_facts();
    test_resize_only_on_change();
    test_keyed_reattach();
    test_detach_exactly_once_and_teardown();
    test_park_and_disabled();
    test_concurrent_nodes();
    test_snapshot_surface();
    test_register_forwards_props();
    return g_failures == 0 ? 0 : 1;
}
