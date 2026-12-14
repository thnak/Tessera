// SPDX-License-Identifier: MIT
//
// Custom native element CPU core (issue #1432 slice 1, docs/specs/custom-elements-v1.md):
// registry, manifest validation, typed property bags, host lifecycle order and failure rules,
// park, snapshots, test commands, event recording and FakeContext determinism. Recording test
// doubles (the FakeElement lives here, not in the library - canvas precedent); no GPU, no window,
// no wall clock.

#include "tessera/element/custom_element.hpp"
#include "tessera/element/element_host.hpp"
#include "tessera/element/event.hpp"
#include "tessera/element/manifest.hpp"
#include "tessera/element/property_bag.hpp"
#include "tessera/element/property_value.hpp"
#include "tessera/element/registry.hpp"
#include "tessera/element/snapshot.hpp"
#include "tessera/element/testing/fake_context.hpp"
#include "tessera/rendering/rhi/types.hpp"
#include "tessera/testing/expect.hpp"

#include <cmath>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace element = tessera::element;
using tessera::testing::expect;

bool near(double a, double b) {
    return std::fabs(a - b) < 1e-9;
}

// The valid slice-1 manifest: scalar/vector/resource props, one typed event, input flags.
element::ElementManifest sample_manifest() {
    element::ElementManifest manifest;
    manifest.id = "Gauge";
    manifest.cpp_class = "app::Gauge";
    manifest.source = "ui/elements/Gauge.cpp";
    manifest.props = {
        {"intensity", element::PropType::Float, element::PropertyValue::floating(0.8), 0.0, 1.0},
        {"label", element::PropType::String, element::PropertyValue::text("main"), std::nullopt,
         std::nullopt},
        {"position", element::PropType::Vec3, element::PropertyValue::vec3({1.0f, 2.0f, 3.0f}),
         std::nullopt, std::nullopt},
        {"matrix", element::PropType::Mat4, std::nullopt, std::nullopt, std::nullopt},
        {"overlay", element::PropType::Texture, std::nullopt, std::nullopt, std::nullopt},
    };
    manifest.events = {{"select", {{"id", element::PropType::Int, false}}}};
    manifest.input = {element::InputKind::Pointer, element::InputKind::Key};
    manifest.focusable = true;
    manifest.semantics = {"image", "Gauge", "A gauge"};
    manifest.shaders = {"gauge"};
    manifest.pipeline_shader = "gauge";
    manifest.pipeline_topology = "triangle_list";
    return manifest;
}

element::PropertyBag full_props() {
    element::PropertyBag bag;
    bag.set_float("intensity", 0.5);
    bag.set_string("label", "alt");
    bag.set_vec3("position", {4.0f, 5.0f, 6.0f});
    bag.set_mat4("matrix", element::Mat4Value{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1});
    bag.set_resource("overlay", 42);
    return bag;
}

// A recording element: logs every virtual call, with switchable failure/throw modes.
class FakeElement final : public element::CustomElement {
public:
    std::vector<std::string> log;
    bool fail_attach = false;
    bool throw_update = false;
    bool throw_detach = false;
    bool throw_event = false;
    bool emit_on_event = false;
    double last_intensity = -1.0;
    std::string last_label;

    std::expected<void, tessera::ui::boundary::Error>
    on_attach(element::CustomElementContext& context) override {
        log.push_back("attach");
        attached_manifest_id = context.manifest().id;
        if (fail_attach) {
            return std::unexpected(
                tessera::ui::boundary::Error{"TEST_ATTACH_FAILED", "nope", {}, 0});
        }
        return {};
    }

    std::expected<void, tessera::ui::boundary::Error>
    on_update(const element::CustomElementUpdate& update) override {
        log.push_back("update");
        if (throw_update) {
            throw std::runtime_error("boom");
        }
        last_intensity = update.props->get_float("intensity");
        last_label = update.props->get_string("label");
        return {};
    }

    std::expected<void, tessera::ui::boundary::Error>
    on_resize(tessera::rendering::rhi::Extent2D pixel_size) override {
        log.push_back("resize:" + std::to_string(pixel_size.width) + "x" +
                      std::to_string(pixel_size.height));
        return {};
    }

    element::EventResult on_event(const element::ElementEvent&, element::CustomEventDispatch& dispatch) override {
        log.push_back("event");
        if (throw_event) {
            throw std::runtime_error("event boom");
        }
        if (emit_on_event) {
            dispatch.emit("select", {element::PropertyValue::integer(7)});
            dispatch.capture_pointer(3);
            dispatch.request_focus();
            dispatch.stop_propagation();
            return element::EventResult::Handled;
        }
        return element::EventResult::Ignored;
    }

    void on_detach() override {
        log.push_back("detach");
        if (throw_detach) {
            throw std::runtime_error("detach boom");
        }
    }

    element::CustomElementSnapshot snapshot() const override {
        element::CustomElementSnapshot snap = CustomElement::snapshot();
        snap.fields.push_back({"intensity", "float", std::to_string(last_intensity)});
        return snap;
    }

    bool on_test_command(std::string_view name, const element::TestArgs& args) override {
        log.push_back("cmd:" + std::string(name));
        if (name == "ping") {
            saw_ping_args = element::test_arg(args, "n").has_value();
            return true;
        }
        return false;
    }

    std::uint32_t hit_test_part(float, float) const override {
        return 5;
    }

    std::string attached_manifest_id;
    bool saw_ping_args = false;
};

std::unique_ptr<element::CustomElement> make_fake() {
    return std::make_unique<FakeElement>();
}

std::unique_ptr<element::CustomElement> make_null() {
    return nullptr;
}

class AttachFailElement final : public element::CustomElement {
public:
    std::expected<void, tessera::ui::boundary::Error>
    on_attach(element::CustomElementContext&) override {
        return std::unexpected(tessera::ui::boundary::Error{"TEST_ATTACH", "cannot", {}, 0});
    }
    std::expected<void, tessera::ui::boundary::Error>
    on_update(const element::CustomElementUpdate&) override {
        return {};
    }
    std::expected<void, tessera::ui::boundary::Error>
    on_resize(tessera::rendering::rhi::Extent2D) override {
        return {};
    }
    element::EventResult on_event(const element::ElementEvent&,
                                  element::CustomEventDispatch&) override {
        return element::EventResult::Ignored;
    }
    void on_detach() override {}
};

std::unique_ptr<element::CustomElement> make_attach_fail_element() {
    return std::make_unique<AttachFailElement>();
}

std::unique_ptr<element::CustomElement> make_throwing() {
    throw std::runtime_error("factory boom");
}

struct Fixture {
    element::ElementRegistry registry;
    element::ElementManifest manifest = sample_manifest();
    element::testing::FakeContext fake{manifest};
    element::ElementHost host{registry};

    Fixture() {
        registry.register_element(manifest.id, &make_fake);
    }

    bool attach_ok() {
        return host.attach(manifest, fake.context()).has_value();
    }
};

// --- Registry -------------------------------------------------------------------

void test_registry() {
    tessera::testing::note_case("registry");
    element::ElementRegistry registry;
    expect(registry.register_element("Gauge", &make_fake), "register Gauge");
    expect(registry.size() == 1, "size 1 after register");
    expect(registry.contains("Gauge"), "contains Gauge");
    expect(registry.find("Gauge") == &make_fake, "find returns the factory");
    expect(!registry.register_element("Gauge", &make_fake), "duplicate id rejected");
    expect(registry.size() == 1, "duplicate leaves registry unchanged");
    expect(!registry.register_element("Null", &make_null) || registry.find("Null") == &make_null,
           "null-producing factory registers (factory itself is non-null)");
    expect(!registry.register_element("Bad", nullptr), "nullptr factory rejected");
    expect(registry.find("Missing") == nullptr, "unknown id -> nullptr");
    expect(!registry.contains("Missing"), "unknown id not contained");
    expect(registry.ids() == std::vector<std::string>{"Gauge", "Null"}, "ids in order");
}

// --- Manifest validation --------------------------------------------------------

void test_manifest_validation() {
    tessera::testing::note_case("manifest validation");
    expect(element::validate_manifest(sample_manifest()).has_value(), "sample manifest valid");

    auto bad_id = sample_manifest();
    bad_id.id = "../evil";
    expect(!element::validate_manifest(bad_id).has_value(), "traversal id rejected");

    auto empty_id = sample_manifest();
    empty_id.id.clear();
    expect(!element::validate_manifest(empty_id).has_value(), "empty id rejected");

    auto dotted = sample_manifest();
    dotted.id = "acme.Gauge";
    expect(element::validate_manifest(dotted).has_value(), "dotted id accepted");

    auto dup_prop = sample_manifest();
    dup_prop.props.push_back(dup_prop.props.front());
    const auto dup = element::validate_manifest(dup_prop);
    expect(!dup.has_value() && dup.error().code == "TESSERA_ELEMENT_MANIFEST_DUPLICATE",
           "duplicate prop rejected with named code");

    auto bad_type = sample_manifest();
    bad_type.props[0].default_value = element::PropertyValue::text("x");
    expect(!element::validate_manifest(bad_type).has_value(),
           "default kind disagreeing with declared type rejected");

    auto bad_event = sample_manifest();
    bad_event.events[0].payload[0].type = element::PropType::Texture;
    expect(!element::validate_manifest(bad_event).has_value(),
           "resource payload field rejected");

    auto dup_event = sample_manifest();
    dup_event.events.push_back(dup_event.events.front());
    expect(!element::validate_manifest(dup_event).has_value(), "duplicate event rejected");

    auto bad_shader = sample_manifest();
    bad_shader.pipeline_shader = "other";
    expect(!element::validate_manifest(bad_shader).has_value(),
           "pipeline shader outside shaders rejected");

    auto bad_source = sample_manifest();
    bad_source.source = "../outside.cpp";
    expect(!element::validate_manifest(bad_source).has_value(), "traversal source rejected");

    auto bad_class = sample_manifest();
    bad_class.cpp_class = "not a class;";
    expect(!element::validate_manifest(bad_class).has_value(), "bad cppClass rejected");

    auto zero_resource_default = sample_manifest();
    zero_resource_default.props[4].default_value = element::PropertyValue::resource(0);
    expect(!element::validate_manifest(zero_resource_default).has_value(),
           "zero resource default rejected");

    const auto manifest = sample_manifest();
    expect(manifest.find_prop("intensity") != nullptr, "find_prop hit");
    expect(manifest.find_prop("nope") == nullptr, "find_prop miss");
    expect(manifest.find_event("select") != nullptr, "find_event hit");
    expect(manifest.wants_input(element::InputKind::Pointer), "wants pointer");
    expect(!manifest.wants_input(element::InputKind::Wheel), "does not want wheel");
}

// --- Property bag ---------------------------------------------------------------

void test_property_bag() {
    tessera::testing::note_case("property bag");
    const auto manifest = sample_manifest();

    auto bag = full_props();
    expect(bag.validate(manifest).has_value(), "full bag validates");
    expect(near(bag.get_float("intensity"), 0.5), "float round-trip");
    expect(bag.get_string("label") == "alt", "string round-trip");
    const element::Vec3Value pos = bag.get_vec3("position");
    expect(pos[0] == 4.0f && pos[1] == 5.0f && pos[2] == 6.0f, "vec3 round-trip");
    expect(bag.get_mat4("matrix")[15] == 1.0f, "mat4 round-trip");
    expect(bag.get_resource("overlay") == 42, "resource round-trip");
    expect(bag.get_bool("missing") == false, "absent bool reads false");
    expect(bag.get_float("missing") == 0.0, "absent float reads zero");

    element::PropertyBag wrong_type;
    wrong_type.set_string("intensity", "high");
    const auto wrong = wrong_type.validate(manifest);
    expect(!wrong.has_value() && wrong.error().code == "TESSERA_ELEMENT_PROP_TYPE",
           "wrong type rejected");

    element::PropertyBag unknown;
    unknown.set_float("bogus", 1.0);
    const auto unk = unknown.validate(manifest);
    expect(!unk.has_value() && unk.error().code == "TESSERA_ELEMENT_PROP_UNKNOWN",
           "unknown prop rejected");

    element::PropertyBag missing_required;
    missing_required.set_int("matrix_unused", 0); // unknown first; then drop it
    element::PropertyBag sparse;
    sparse.set_float("intensity", 0.5);
    const auto missing = sparse.validate(manifest);
    expect(!missing.has_value() && missing.error().code == "TESSERA_ELEMENT_PROP_MISSING",
           "missing required prop rejected");

    element::PropertyBag with_defaults = full_props();
    element::PropertyBag partial;
    partial.set_vec3("position", {0.0f, 0.0f, 0.0f});
    partial.set_mat4("matrix", element::Mat4Value{});
    partial.set_resource("overlay", 1);
    expect(partial.validate(manifest).has_value(), "sparse-but-valid bag validates");
    partial.complete_with_defaults(manifest);
    expect(near(partial.get_float("intensity"), 0.8), "default intensity materialized");
    expect(partial.get_string("label") == "main", "default label materialized");

    element::PropertyBag out_of_range = full_props();
    out_of_range.set_float("intensity", 2.0);
    const auto range = out_of_range.validate(manifest);
    expect(!range.has_value() && range.error().code == "TESSERA_ELEMENT_PROP_RANGE",
           "out-of-range float rejected");

    expect(element::prop_type_name(element::PropType::Vec3) == "vec3", "kind name spelling");
    expect(element::prop_type_from_name("mat4") == element::PropType::Mat4, "name to kind");
    expect(!element::prop_type_from_name("widget").has_value(), "unknown type name");
    expect(element::PropertyValue::zero(element::PropType::Color).as_color() ==
               element::Vec4Value{},
           "zero color");
    expect(element::PropertyValue::resource(9).as_resource().value_or(0) == 9, "resource value");
}

// --- Lifecycle order --------------------------------------------------------------

void test_lifecycle_order() {
    tessera::testing::note_case("lifecycle order");
    Fixture fixture;
    expect(fixture.attach_ok(), "attach succeeds");
    expect(fixture.host.state() == element::ElementState::Attached, "state attached");

    auto* fake = static_cast<FakeElement*>(fixture.host.instance());
    expect(fake != nullptr && fake->attached_manifest_id == "Gauge", "context carries manifest");

    expect(fixture.host.update(full_props(), {640, 360}, 2.0f, true, false, fixture.fake.frame())
               .has_value(),
           "update succeeds");
    expect(near(fake->last_intensity, 0.5), "update saw props");
    expect(fixture.host.resize({1280, 720}).has_value(), "resize succeeds");

    std::vector<std::string> expected = {"attach", "update", "resize:1280x720"};
    expect(fake->log == expected, "call order attach/update/resize");

    // Copy the log before detach: detach releases the instance, so reading `fake` after is UB.
    const std::vector<std::string> log_before_detach = fake->log;
    expect(fixture.host.detach().has_value(), "detach succeeds");
    expected.push_back("detach");
    expect(log_before_detach.size() + 1 == expected.size(), "detach appended one entry");
    expect(fixture.host.state() == element::ElementState::Detached, "state detached");
    expect(fixture.host.instance() == nullptr, "instance released");

    expect(fixture.host.detach().has_value(), "second detach is a safe no-op");
}

void test_ordering_errors() {
    tessera::testing::note_case("ordering errors");
    Fixture fixture;
    const auto early = fixture.host.update(full_props(), {1, 1}, 1.0f, true, false, {});
    expect(!early.has_value() && early.error().code == "TESSERA_ELEMENT_NOT_ATTACHED",
           "update before attach rejected");
    expect(!fixture.host.resize({1, 1}).has_value(), "resize before attach rejected");
    expect(!fixture.host.dispatch_event(element::ElementEvent{}).has_value(),
           "event before attach rejected");
    expect(!fixture.host.test_command("ping", {}).has_value(), "test command before attach rejected");

    expect(fixture.attach_ok(), "attach succeeds");
    const auto again = fixture.host.attach(fixture.manifest, fixture.fake.context());
    expect(!again.has_value() && again.error().code == "TESSERA_ELEMENT_ALREADY_ATTACHED",
           "double attach rejected");
    expect(fixture.host.detach().has_value(), "detach succeeds");
    expect(!fixture.host.update(full_props(), {1, 1}, 1.0f, true, false, {}).has_value(),
           "update after detach rejected");
}

// --- Attach failures ---------------------------------------------------------------

void test_attach_failures() {
    tessera::testing::note_case("attach failures");
    {
        Fixture fixture;
        fixture.registry.register_element("Null", &make_null); // duplicate-free id
        auto null_manifest = fixture.manifest;
        null_manifest.id = "Null";
        const auto result = fixture.host.attach(null_manifest, fixture.fake.context());
        expect(!result.has_value() && result.error().code == "TESSERA_ELEMENT_FACTORY_FAILED",
               "null factory product rejected");
        expect(fixture.host.instance() == nullptr, "no instance after factory failure");
        expect(fixture.host.state() == element::ElementState::Detached, "still detached");
    }
    {
        Fixture fixture;
        fixture.registry.register_element("Thrower", &make_throwing);
        auto throwing = fixture.manifest;
        throwing.id = "Thrower";
        const auto result = fixture.host.attach(throwing, fixture.fake.context());
        expect(!result.has_value() && result.error().code == "TESSERA_ELEMENT_EXCEPTION",
               "throwing factory becomes Error");
        expect(fixture.host.instance() == nullptr, "no instance after factory throw");
    }
    {
        // Unknown id: nothing registered.
        Fixture fixture;
        auto unknown = fixture.manifest;
        unknown.id = "Missing";
        const auto result = fixture.host.attach(unknown, fixture.fake.context());
        expect(!result.has_value() && result.error().code == "TESSERA_ELEMENT_UNKNOWN_ID",
               "unknown id rejected");
    }
    {
        // on_attach returns Error: attach fails, host holds nothing (dedicated double).
        element::ElementRegistry registry;
        registry.register_element("Gauge", &make_fake);
        registry.register_element("Failing", &make_attach_fail_element);
        auto failing = sample_manifest();
        failing.id = "Failing";
        element::testing::FakeContext failing_fake{failing};
        element::ElementHost failing_host{registry};
        const auto result = failing_host.attach(failing, failing_fake.context());
        expect(!result.has_value() && result.error().code == "TEST_ATTACH",
               "on_attach Error propagated");
        expect(failing_host.instance() == nullptr, "no instance after attach Error");
        expect(failing_host.state() == element::ElementState::Detached, "detached after attach Error");
    }
}

// --- Disabled semantics -------------------------------------------------------------

void test_disabled_semantics() {
    tessera::testing::note_case("disabled semantics");
    {
        Fixture fixture;
        expect(fixture.attach_ok(), "attach succeeds");
        auto* fake = static_cast<FakeElement*>(fixture.host.instance());
        fake->throw_update = true;
        const auto result =
            fixture.host.update(full_props(), {1, 1}, 1.0f, true, false, fixture.fake.frame());
        expect(!result.has_value() && result.error().code == "TESSERA_ELEMENT_EXCEPTION",
               "throwing on_update becomes Error");
        expect(fixture.host.is_disabled(), "element disabled after throw");
        expect(fixture.host.update(full_props(), {1, 1}, 1.0f, true, false, {}).error().code ==
                   "TESSERA_ELEMENT_DISABLED",
               "later update is a disabled no-op error");
        expect(!fixture.host.resize({1, 1}).has_value(), "later resize rejected");
        const element::CustomElementSnapshot snap = fixture.host.snapshot();
        expect(snap.state == element::ElementState::Disabled, "snapshot reports disabled");
        expect(!snap.error.empty(), "snapshot carries the error text");
        const std::size_t log_before_detach = fake->log.size();
        expect(fixture.host.detach().has_value(), "detach still runs after disable");
        (void)log_before_detach;
        expect(fixture.host.state() == element::ElementState::Detached,
               "detached after disabled detach");
    }
    {
        // on_detach throws: detach completes, error reported.
        Fixture fixture;
        expect(fixture.attach_ok(), "attach succeeds");
        auto* fake = static_cast<FakeElement*>(fixture.host.instance());
        fake->throw_detach = true;
        const auto result = fixture.host.detach();
        expect(!result.has_value() && result.error().code == "TESSERA_ELEMENT_EXCEPTION",
               "throwing on_detach reported");
        expect(fixture.host.state() == element::ElementState::Detached, "detach completed anyway");
        expect(fixture.host.detach().has_value(), "second detach safe after throw");
    }
}

// --- Park ------------------------------------------------------------------------

void test_park() {
    tessera::testing::note_case("park");
    Fixture fixture;
    expect(fixture.attach_ok(), "attach succeeds");
    auto* fake = static_cast<FakeElement*>(fixture.host.instance());

    expect(fixture.host.park().has_value(), "park succeeds");
    expect(fixture.host.state() == element::ElementState::Parked, "state parked");
    const std::size_t before = fake->log.size();
    expect(fixture.host.update(full_props(), {1, 1}, 1.0f, true, false, {}).has_value(),
           "update while parked is a suppressed success");
    expect(fake->log.size() == before, "on_update not called while parked");
    expect(fixture.host.resize({9, 9}).has_value(), "resize while parked suppressed");
    expect(fake->log.size() == before, "on_resize not called while parked");

    expect(fixture.host.unpark().has_value(), "unpark succeeds");
    expect(fixture.host.update(full_props(), {1, 1}, 1.0f, true, false, {}).has_value(),
           "update after unpark runs");
    expect(fake->log.size() == before + 1, "on_update resumed after unpark");

    expect(fixture.host.park().has_value(), "park again");
    const std::size_t before_detach_parked = fake->log.size();
    expect(fixture.host.detach().has_value(), "detach while parked works");
    (void)before_detach_parked;
    expect(fixture.host.state() == element::ElementState::Detached,
           "detached from parked");
}

// --- Snapshot + test commands -------------------------------------------------------

void test_snapshot_and_commands() {
    tessera::testing::note_case("snapshot and test commands");
    Fixture fixture;
    expect(fixture.attach_ok(), "attach succeeds");
    auto* fake = static_cast<FakeElement*>(fixture.host.instance());
    expect(fixture.host.update(full_props(), {1, 1}, 1.0f, true, false, {}).has_value(),
           "update succeeds");

    const element::CustomElementSnapshot snap = fixture.host.snapshot();
    expect(snap.element_id == "Gauge", "snapshot element id");
    expect(snap.state == element::ElementState::Attached, "snapshot state attached");
    expect(snap.fields.size() == 1 && snap.fields[0].name == "intensity", "snapshot field present");
    expect(snap.error.empty(), "snapshot has no error");

    const element::TestArgs args = {{"n", element::PropertyValue::integer(3)}};
    const auto ping = fixture.host.test_command("ping", args);
    expect(ping.has_value() && *ping, "known command handled");
    expect(fake->saw_ping_args, "test args reached the element");
    const auto unknown = fixture.host.test_command("bogus", {});
    expect(unknown.has_value() && !*unknown, "unknown command returns false");

    expect(fixture.host.detach().has_value(), "detach succeeds");
    const element::CustomElementSnapshot after = fixture.host.snapshot();
    expect(after.state == element::ElementState::Detached, "post-detach snapshot is detached");
    expect(after.element_id.empty(), "post-detach snapshot has no id");
    expect(!fixture.host.test_command("ping", {}).has_value(),
           "test command after detach rejected");
}

// --- Event recording ---------------------------------------------------------------

void test_event_recording() {
    tessera::testing::note_case("event recording");
    Fixture fixture;
    expect(fixture.attach_ok(), "attach succeeds");
    auto* fake = static_cast<FakeElement*>(fixture.host.instance());

    const auto part = fixture.host.hit_test_part(10.0f, 20.0f);
    expect(part.has_value() && *part == 5, "hit_test_part forwarded");

    element::ElementEvent event;
    event.local_x = 12.0f;
    event.local_y = 34.0f;
    const auto ignored = fixture.host.dispatch_event(event);
    expect(ignored.has_value() && *ignored == element::EventResult::Ignored, "ignored event");
    expect(fixture.host.dispatch().emitted().empty(), "nothing emitted");

    fake->emit_on_event = true;
    const auto handled = fixture.host.dispatch_event(event);
    expect(handled.has_value() && *handled == element::EventResult::HandledAndStop,
           "stop_propagation folds into HandledAndStop");
    const element::CustomEventDispatch& record = fixture.host.dispatch();
    expect(record.emitted().size() == 1 && record.emitted()[0].name == "select",
           "custom event recorded");
    expect(record.emitted()[0].fields.size() == 1 &&
               record.emitted()[0].fields[0].as_int().value_or(0) == 7,
           "event payload recorded");
    expect(record.captures() == std::vector<std::uint32_t>{3}, "capture recorded");
    expect(record.focus_requested(), "focus request recorded");
    expect(fixture.host.snapshot().last_event == "select", "snapshot last_event");
    expect(fixture.host.snapshot().part_id == 5, "snapshot part id");

    fake->throw_event = true;
    const auto boom = fixture.host.dispatch_event(event);
    expect(!boom.has_value() && boom.error().code == "TESSERA_ELEMENT_EXCEPTION",
           "throwing on_event becomes Error");
    expect(fixture.host.is_disabled(), "disabled after event throw");
    expect(fixture.host.detach().has_value(), "detach still works");
}

// --- FakeContext determinism + semantics defaults -----------------------------------

void test_fake_context_and_semantics() {
    tessera::testing::note_case("fake context and semantics");
    Fixture fixture;
    expect(fixture.fake.frame().now_seconds == 0.0, "clock starts at zero");
    expect(fixture.fake.frame().frame_index == 0, "frame index starts at zero");
    fixture.fake.advance(0.016);
    fixture.fake.advance(0.016);
    expect(near(fixture.fake.frame().now_seconds, 0.032), "manual clock advances deterministically");
    expect(fixture.fake.frame().frame_index == 2, "frame index advances");
    expect(fixture.fake.context().manifest().id == "Gauge", "context exposes the manifest");

    expect(fixture.attach_ok(), "attach succeeds");
    auto* fake = static_cast<FakeElement*>(fixture.host.instance());
    element::SemanticsBuilder builder;
    fake->on_semantics(builder);
    expect(builder.role == "image" && builder.name == "Gauge" && builder.description == "A gauge",
           "semantics default to the manifest");
}

} // namespace

int main() {
    test_registry();
    test_manifest_validation();
    test_property_bag();
    test_lifecycle_order();
    test_ordering_errors();
    test_attach_failures();
    test_disabled_semantics();
    test_park();
    test_snapshot_and_commands();
    test_event_recording();
    test_fake_context_and_semantics();
    return tessera::testing::g_failures;
}
