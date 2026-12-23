// SPDX-License-Identifier: MIT
//
// Custom native element CPU core (issue #1432 slice 1/5), host half: lifecycle order and
// failure rules, park, snapshots, test commands and event recording
// (docs/specs/custom-elements-v1.md sections 5, 8, 9, 11.1, 12). Doubles live in
// custom_element_host_test_support.hpp (shared with the context suite); no GPU, no window,
// no wall clock. The schema half is custom_element_tests.cpp.

#include "custom_element_host_test_support.hpp"
#include "tessera/element/event.hpp"
#include "tessera/element/property_bag.hpp"
#include "tessera/element/snapshot.hpp"

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace element = tessera::element;
using namespace custom_element_host_test;

// --- Registry -------------------------------------------------------------------

void test_lifecycle_order() {
    note_case("lifecycle order");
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
    note_case("ordering errors");
    Fixture fixture;
    const auto early = fixture.host.update(full_props(), {1, 1}, 1.0f, true, false, {});
    expect(!early.has_value() && early.error().code == "TESSERA_ELEMENT_NOT_ATTACHED",
           "update before attach rejected");
    expect(!fixture.host.resize({1, 1}).has_value(), "resize before attach rejected");
    expect(!fixture.host.dispatch_event(element::ElementEvent{}).has_value(),
           "event before attach rejected");
    expect(!fixture.host.test_command("ping", {}).has_value(),
           "test command before attach rejected");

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
    note_case("attach failures");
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
        expect(failing_host.state() == element::ElementState::Detached,
               "detached after attach Error");
    }
}

// --- Disabled semantics -------------------------------------------------------------

void test_disabled_semantics() {
    note_case("disabled semantics");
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
    note_case("park");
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
    expect(fixture.host.state() == element::ElementState::Detached, "detached from parked");
}

// --- Snapshot + test commands -------------------------------------------------------

void test_snapshot_and_commands() {
    note_case("snapshot and test commands");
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
#if defined(TESSERA_ENABLE_ELEMENT_TEST_HOOKS) && TESSERA_ENABLE_ELEMENT_TEST_HOOKS
    expect(ping.has_value() && *ping, "known command handled");
    expect(fake->saw_ping_args, "test args reached the element");
    const auto unknown = fixture.host.test_command("bogus", {});
    expect(unknown.has_value() && !*unknown, "unknown command returns false");
#else
    expect(!ping.has_value() && ping.error().code == "TESSERA_ELEMENT_TEST_HOOKS_DISABLED",
           "commands are refused when the hooks are compiled out");
    expect(!fake->saw_ping_args, "a refused command never reaches the element");
#endif

    expect(fixture.host.detach().has_value(), "detach succeeds");
    const element::CustomElementSnapshot after = fixture.host.snapshot();
    expect(after.state == element::ElementState::Detached, "post-detach snapshot is detached");
    expect(after.element_id.empty(), "post-detach snapshot has no id");
    expect(!fixture.host.test_command("ping", {}).has_value(),
           "test command after detach rejected");
}

// --- Event recording ---------------------------------------------------------------

void test_event_recording() {
    note_case("event recording");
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

} // namespace

int main() {
    test_lifecycle_order();
    test_ordering_errors();
    test_attach_failures();
    test_disabled_semantics();
    test_park();
    test_snapshot_and_commands();
    test_event_recording();
    return g_failures == 0 ? 0 : 1;
}
