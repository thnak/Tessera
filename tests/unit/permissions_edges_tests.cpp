// SPDX-License-Identifier: MIT
//
// The permissions contract suite, part two (issue #451, docs/specs/permissions-v1.md): platform
// failures, a refused request, an answer after destruction (section 5 rule 9), `refresh` after a
// Settings change (section 9 item 5), the observation surface and the reactive cells (gap G7).
//
// Part one (`permissions_tests.cpp`) covers the state model, coalescing and the declaration rule.

#include "permissions_test_support.hpp"

#include <string>
#include <vector>

namespace permissions_test::cases {

using appfw::Permission;
using appfw::PermissionState;

// A platform failure leaves the state where it was: rule 8 says the table moves only on a state
// answer, and guessing that a prompt was shown is exactly what that rule forbids.
void test_a_platform_failure_leaves_the_state_alone() {
    Fixture fixture;
    fixture.backend.push_failure("backend unavailable");
    const auto result = fixture.ask(appfw::Permission::Camera);
    expect(!result.ok(), "a platform failure is an error");
    expect(result.error.kind == appfw::PermissionErrorKind::Platform,
           "the error names the platform");
    expect(fixture.service->status(appfw::Permission::Camera) ==
               appfw::PermissionState::NotDetermined,
           "the state did not move");
}

// A back end that refuses the request at all (exhausted script) is `Unsupported`, and the pending
// entry is removed so a retry is not coalesced onto a request that will never finish.
void test_a_refused_request_does_not_leave_a_stuck_pending_entry() {
    Fixture fixture;
    // No script pushed: the fake refuses.
    const auto result = fixture.ask(appfw::Permission::Camera);
    expect(result.error.kind == appfw::PermissionErrorKind::Unsupported,
           "a refused request reports unsupported");

    // A retry must reach the platform, not coalesce onto the dead entry.
    fixture.backend.push_outcome(appfw::PermissionState::Granted);
    const auto retry = fixture.ask(appfw::Permission::Camera);
    expect(retry.state == appfw::PermissionState::Granted, "the retry was asked and granted");
}

// Spec section 5 rule 9: an answer that arrives after the service is gone is dropped, never
// delivered into freed state.
void test_an_answer_after_destruction_is_dropped() {
    Fixture fixture;
    fixture.backend.push_outcome(appfw::PermissionState::Granted, 100);

    bool called = false;
    (void)fixture.service->submit(appfw::Permission::Camera, {}, {},
                                  [&called](appfw::PermissionResult) { called = true; });

    // Destroy the service while the prompt is up, then let the platform answer.
    fixture.service.reset();
    fixture.clock.advance(0.1);
    fixture.backend.deliver_due();
    (void)fixture.completions.run(16);

    expect(!called, "a late answer was not delivered to a destroyed service");
}

// --- 6. refresh (spec section 9 item 5)
// -------------------------------------------------------------

// The OS can change the answer while the app is backgrounded (the user visited Settings). `refresh`
// re-reads without prompting, and reports how many states moved.
void test_refresh_picks_up_a_change_made_in_settings() {
    Fixture fixture;
    fixture.backend.push_outcome(appfw::PermissionState::Denied);
    (void)fixture.ask(appfw::Permission::Camera);
    expect(fixture.service->status(appfw::Permission::Camera) == appfw::PermissionState::Denied,
           "the app knows the denial");

    // The user grants it in Settings while the app is away.
    fixture.backend.set_state(appfw::Permission::Camera, appfw::PermissionState::Granted);
    const std::size_t changed = fixture.service->refresh();
    expect(changed == 1, "refresh reports the one change");
    expect(fixture.service->status(appfw::Permission::Camera) == appfw::PermissionState::Granted,
           "the state table picked it up");
    expect(fixture.backend.requests_for(appfw::Permission::Camera) == 1, "refresh did not prompt");
}

// --- 7. Observation
// ---------------------------------------------------------------------------------

void test_a_finished_ticket_reports_its_result() {
    Fixture fixture;
    fixture.backend.push_outcome(appfw::PermissionState::Granted);
    const appfw::PermissionTicket ticket =
        fixture.service->submit(appfw::Permission::Camera, {}, {}, {});
    fixture.settle();

    const std::optional<appfw::PermissionResult> stored = fixture.service->result_of(ticket);
    expect(stored.has_value(), "a finished ticket has a result");
    if (stored.has_value()) {
        expect(stored->state == appfw::PermissionState::Granted, "and it is the granted state");
    }
    expect(!fixture.service->result_of(appfw::PermissionTicket{999}).has_value(),
           "an unknown ticket has none");
}

// The record bound evicts the oldest terminal record; `max_records = 1` makes that observable.
void test_the_record_bound_evicts_the_oldest() {
    Fixture fixture(appfw::all_permissions_mask(), 1);
    fixture.backend.push_outcome(appfw::PermissionState::Granted);
    const appfw::PermissionTicket first =
        fixture.service->submit(appfw::Permission::Camera, {}, {}, {});
    fixture.settle();

    fixture.backend.push_outcome(appfw::PermissionState::Denied);
    const appfw::PermissionTicket second =
        fixture.service->submit(appfw::Permission::Microphone, {}, {}, {});
    fixture.settle();

    expect(!fixture.service->result_of(first).has_value(), "the oldest record was evicted");
    expect(fixture.service->result_of(second).has_value(), "the newest record is kept");
}

// The rationale is the app's text: the module passes it through and never writes prose.
void test_the_rationale_reaches_the_platform_unmodified() {
    Fixture fixture;
    fixture.backend.push_outcome(appfw::PermissionState::Granted);
    appfw::PermissionRequestOptions options;
    options.rationale = "To scan the code on the box.";
    (void)fixture.ask(appfw::Permission::Camera, 0, options);

    expect(fixture.backend.received().size() == 1, "one prompt was recorded");
    if (!fixture.backend.received().empty()) {
        expect(fixture.backend.received()[0].rationale == "To scan the code on the box.",
               "the app's sentence reached the platform verbatim");
    }
}

// The name table is the config parser's vocabulary, so a typo must not resolve.
void test_permission_names_round_trip_and_reject_typos() {
    for (const appfw::Permission permission :
         {appfw::Permission::Camera, appfw::Permission::Microphone, appfw::Permission::Location,
          appfw::Permission::Notifications, appfw::Permission::PhotoLibrary,
          appfw::Permission::FileAccess}) {
        appfw::Permission parsed = appfw::Permission::Camera;
        expect(appfw::permission_from_name(appfw::permission_name(permission), parsed),
               "a name round-trips");
        expect(parsed == permission, "and resolves to the same permission");
    }
    appfw::Permission ignored = appfw::Permission::Camera;
    expect(!appfw::permission_from_name("camra", ignored), "a typo does not resolve");
    expect(!appfw::permission_from_name("Camera", ignored), "the ids are case-sensitive");
}

// The two predicates the UI branches on. `askable` is false exactly for the states where offering
// "try again" would be a lie.
void test_askable_matches_the_states_that_can_prompt() {
    expect(appfw::permission_askable(appfw::PermissionState::NotDetermined),
           "never asked is askable");
    expect(appfw::permission_askable(appfw::PermissionState::Denied), "a denial is askable");
    expect(!appfw::permission_askable(appfw::PermissionState::Granted), "granted needs no ask");
    expect(!appfw::permission_askable(appfw::PermissionState::PermanentlyDenied),
           "a permanent denial cannot be asked");
    expect(!appfw::permission_askable(appfw::PermissionState::Restricted),
           "a policy refusal cannot be asked");
    expect(appfw::permission_usable(appfw::PermissionState::Granted), "granted is usable");
    expect(!appfw::permission_usable(appfw::PermissionState::Denied), "denied is not usable");
}

// --- 8. Reactive cells (gap G7, ADR-050 section 6) ---------------------------------------------
//
// `status()` is a cached read; these cases prove the cells mirror it. Notifications are counted
// through the fixture's scheduler (hand-flushed, like every other scheduler in the suite), and the
// values are the cells' own, so a publish that never reached the cell - or reached it twice within
// one flush - fails here rather than in a component.

namespace {

// Records every notification of one cell, in order. The callback shape is Observable's
// C-function-plus-context: no closure, so the recorder is a plain struct.
struct Recorder {
    std::vector<appfw::PermissionState> states;
    std::vector<std::string> names;
    std::vector<bool> usable;

    static void on_state(void* context, const appfw::PermissionState& state) {
        static_cast<Recorder*>(context)->states.push_back(state);
    }
    static void on_name(void* context, const std::string& name) {
        static_cast<Recorder*>(context)->names.push_back(name);
    }
    static void on_usable(void* context, const bool& usable) {
        static_cast<Recorder*>(context)->usable.push_back(usable);
    }
};

} // namespace

// Seeded at construction, not published: the cell holds the platform's answer from the first read,
// and a subscriber hears nothing until the state actually moves.
void test_observable_cells_start_at_the_seeded_state() {
    Fixture fixture;
    fixture.backend.set_state(appfw::Permission::Microphone, appfw::PermissionState::Granted);

    // A fresh service over the fake: the microphone was already granted before the app started.
    appfw::PermissionConfig config;
    config.declared = appfw::all_permissions_mask();
    appfw::PermissionService service(config, fixture.backend, fixture.completions,
                                     fixture.scheduler);

    expect(service.status(appfw::Permission::Microphone) == appfw::PermissionState::Granted,
           "status() seeds from the platform");
    expect(service.permission_state(appfw::Permission::Microphone).get() ==
               appfw::PermissionState::Granted,
           "the state cell seeds from the platform too");
    expect(service.permission_state_name(appfw::Permission::Microphone).get() == "granted",
           "the name cell seeds with the same answer");
    expect(service.permission_usable(appfw::Permission::Microphone).get(),
           "the usable cell agrees");
    expect(service.permission_state(appfw::Permission::Camera).get() ==
               appfw::PermissionState::NotDetermined,
           "an unasked permission seeds NotDetermined");
    expect(!service.permission_state(appfw::Permission::Camera).dirty(),
           "seeding is not a change: nothing is queued, so no flush notifies");

    Recorder recorder;
    auto subscription = service.permission_state(appfw::Permission::Microphone)
                            .subscribe(&Recorder::on_state, &recorder);
    (void)fixture.scheduler.flush();
    expect(recorder.states.empty(), "a subscriber hears nothing for the seeded value");
}

// The grant flow: one publish per change, coalesced to one notification per flush, and the string
// and bool cells move with the typed one.
void test_a_grant_publishes_once_per_flush() {
    Fixture fixture;
    Recorder recorder;
    auto state_sub = fixture.service->permission_state(appfw::Permission::Camera)
                         .subscribe(&Recorder::on_state, &recorder);
    auto name_sub = fixture.service->permission_state_name(appfw::Permission::Camera)
                        .subscribe(&Recorder::on_name, &recorder);
    auto usable_sub = fixture.service->permission_usable(appfw::Permission::Camera)
                          .subscribe(&Recorder::on_usable, &recorder);

    fixture.backend.push_outcome(appfw::PermissionState::Granted);
    (void)fixture.ask(appfw::Permission::Camera);

    expect(recorder.states.empty(), "set() never notifies inline; the flush delivers");
    expect(fixture.scheduler.flush().updated == 3, "the three cells each updated once");
    expect(recorder.states.size() == 1, "one notification for the grant");
    expect(!recorder.states.empty() && recorder.states.front() == appfw::PermissionState::Granted,
           "the granted state was published");
    expect(recorder.names.size() == 1 && recorder.names.front() == "granted",
           "the name cell published the same transition");
    expect(recorder.usable.size() == 1 && recorder.usable.front(),
           "the usable cell flipped with the grant");
}

// A refusal the OS will not re-ask is its own published state - the "denied, open settings" case
// gap G7 exists for. The usable cell does not move, so it stays silent.
void test_a_permanent_denial_publishes_as_its_own_state() {
    Fixture fixture;
    Recorder recorder;
    auto state_sub = fixture.service->permission_state(appfw::Permission::Location)
                         .subscribe(&Recorder::on_state, &recorder);
    auto name_sub = fixture.service->permission_state_name(appfw::Permission::Location)
                        .subscribe(&Recorder::on_name, &recorder);
    auto usable_sub = fixture.service->permission_usable(appfw::Permission::Location)
                          .subscribe(&Recorder::on_usable, &recorder);

    fixture.backend.push_permanently_denied();
    (void)fixture.ask(appfw::Permission::Location);
    (void)fixture.scheduler.flush();

    expect(recorder.states.size() == 1 &&
               recorder.states.front() == appfw::PermissionState::PermanentlyDenied,
           "permanent denial is published as its own state, not folded into Denied");
    expect(recorder.names.size() == 1 && recorder.names.front() == "permanently-denied",
           "the name cell is the string a TSX component branches on");
    expect(recorder.usable.empty(), "the usable cell never moved, so it never published");
}

// Re-learning the held state publishes nothing: a second ask is answered by policy with the same
// state, and `set()`'s compare makes it a no-op. This is the never-notify-for-unchanged half of
// the contract - a component subscribed to a granted permission is not re-rendered by every ask.
void test_an_unchanged_state_publishes_nothing() {
    Fixture fixture;
    fixture.backend.push_outcome(appfw::PermissionState::Granted);
    (void)fixture.ask(appfw::Permission::Camera);
    // The fake reports what its table holds, not what a prompt answered - on a real platform the
    // OS's answer *is* what `status()` later returns, so sync the fake to the learned state.
    fixture.backend.set_state(appfw::Permission::Camera, appfw::PermissionState::Granted);
    // Drain the grant's own notification before subscribing below: an unflushed ticket from the
    // first ask would otherwise update (and notify a late subscriber of) the already-held value.
    (void)fixture.scheduler.flush();

    Recorder recorder;
    auto subscription = fixture.service->permission_state(appfw::Permission::Camera)
                            .subscribe(&Recorder::on_state, &recorder);
    const std::uint64_t version =
        fixture.service->permission_state(appfw::Permission::Camera).version();

    (void)fixture.ask(appfw::Permission::Camera); // answered by policy, same state
    expect(fixture.scheduler.flush().updated == 0, "no cell updated on an unchanged answer");
    expect(recorder.states.empty(), "the subscriber heard nothing");
    expect(fixture.service->permission_state(appfw::Permission::Camera).version() == version,
           "the version did not move");
}

// Two changes before one flush (a request completes, then the user flips the answer in Settings
// and the app refreshes on Resume) coalesce: the subscriber sees the latest state once. This is
// Observable's own contract, exercised through the service's publish points.
void test_two_changes_before_one_flush_coalesce_to_one_notification() {
    Fixture fixture;
    Recorder recorder;
    auto subscription = fixture.service->permission_state(appfw::Permission::Camera)
                            .subscribe(&Recorder::on_state, &recorder);

    fixture.backend.push_denied();
    (void)fixture.ask(appfw::Permission::Camera); // NotDetermined -> Denied
    fixture.backend.set_state(appfw::Permission::Camera, appfw::PermissionState::Granted);
    (void)fixture.service->refresh(); // Denied -> Granted, same flush window

    (void)fixture.scheduler.flush();
    expect(recorder.states.size() == 1, "two sets, one flush, one notification");
    expect(!recorder.states.empty() && recorder.states.front() == appfw::PermissionState::Granted,
           "the subscriber sees the latest state, not the intermediate one");
}

// `refresh()` is the Resume path (spec section 9 item 5): a Settings change the app learns about
// without a request publishes exactly like a request answer, and refreshes with nothing changed
// publish nothing.
void test_refresh_publishes_a_settings_change() {
    Fixture fixture;
    fixture.backend.push_outcome(appfw::PermissionState::Denied);
    (void)fixture.ask(appfw::Permission::Camera);
    // Sync the fake's table to the learned answer (see the unchanged-state case): only a later
    // *divergence* here is a Settings change.
    fixture.backend.set_state(appfw::Permission::Camera, appfw::PermissionState::Denied);
    (void)fixture.scheduler.flush(); // drain the denial's own notification (see the case above)

    Recorder recorder;
    auto subscription = fixture.service->permission_state(appfw::Permission::Camera)
                            .subscribe(&Recorder::on_state, &recorder);

    expect(fixture.service->refresh() == 0, "nothing changed yet");
    (void)fixture.scheduler.flush();
    expect(recorder.states.empty(), "an unchanged refresh publishes nothing");

    fixture.backend.set_state(appfw::Permission::Camera, appfw::PermissionState::Granted);
    expect(fixture.service->refresh() == 1, "the Settings change is picked up");
    (void)fixture.scheduler.flush();
    expect(recorder.states.size() == 1 &&
               recorder.states.front() == appfw::PermissionState::Granted,
           "refresh published the new state");
    expect(fixture.service->permission_state_name(appfw::Permission::Camera).get() == "granted",
           "the name cell kept up");
}

// The promptless row (spec section 3): granted by presence is a published transition even though
// no prompt ran - the caller's UI must learn it without a manual refresh.
void test_a_promptless_grant_publishes() {
    Fixture fixture;
    Recorder recorder;
    auto subscription = fixture.service->permission_state(appfw::Permission::FileAccess)
                            .subscribe(&Recorder::on_state, &recorder);

    fixture.backend.set_promptless(appfw::Permission::FileAccess, true);
    (void)fixture.service->refresh();
    (void)fixture.scheduler.flush();
    recorder.states.clear();

    (void)fixture.ask(appfw::Permission::FileAccess);
    (void)fixture.scheduler.flush();

    expect(fixture.service->status(appfw::Permission::FileAccess) ==
               appfw::PermissionState::Granted,
           "the promptless permission resolves Granted");
    expect(recorder.states.size() == 1 &&
               recorder.states.front() == appfw::PermissionState::Granted,
           "and the cell published it");
}

// An error answer publishes nothing (spec section 5 rule 8): the cells mirror `status()`, and a
// failed platform call moves neither.
void test_an_error_answer_publishes_nothing() {
    Fixture fixture;
    Recorder recorder;
    auto subscription = fixture.service->permission_state(appfw::Permission::Camera)
                            .subscribe(&Recorder::on_state, &recorder);

    fixture.backend.push_failure("backend unavailable");
    (void)fixture.ask(appfw::Permission::Camera);
    (void)fixture.scheduler.flush();

    expect(recorder.states.empty(), "a platform failure published nothing");
    expect(fixture.service->permission_state(appfw::Permission::Camera).get() ==
               appfw::PermissionState::NotDetermined,
           "the cell still mirrors the unchanged table");
}

// Every subscriber hears the change, and unsubscribing one (even mid-flight, before the flush)
// leaves the others - and the cells - intact.
void test_multiple_subscribers_and_unsubscribe_mid_flight() {
    Fixture fixture;
    Recorder first;
    Recorder second;
    Recorder third;
    auto sub_first = fixture.service->permission_state(appfw::Permission::Camera)
                         .subscribe(&Recorder::on_state, &first);
    auto sub_second = fixture.service->permission_state(appfw::Permission::Camera)
                          .subscribe(&Recorder::on_state, &second);
    auto sub_third = fixture.service->permission_state(appfw::Permission::Camera)
                         .subscribe(&Recorder::on_state, &third);
    expect(fixture.service->permission_state(appfw::Permission::Camera).observer_count() == 3,
           "three observers are registered");

    fixture.backend.push_outcome(appfw::PermissionState::Granted);
    (void)fixture.ask(appfw::Permission::Camera);
    sub_second.unsubscribe(); // mid-flight: the change is queued, the flush has not run

    (void)fixture.scheduler.flush();
    expect(first.states.size() == 1, "the first subscriber heard the grant");
    expect(second.states.empty(), "an unsubscribed observer is not called for a queued change");
    expect(third.states.size() == 1, "the third subscriber heard it too");
    expect(fixture.service->permission_state(appfw::Permission::Camera).observer_count() == 2,
           "the registry dropped only the gone observer");

    // And a subscription released after the observable's flushes are done is still safe: the
    // remaining subscriptions unsubscribe cleanly when they go out of scope at the case's end.
    fixture.backend.push_outcome(appfw::PermissionState::Granted);
    (void)fixture.ask(appfw::Permission::Camera);
    (void)fixture.scheduler.flush();
    expect(first.states.size() == 1, "a policy answer with the same state added no notification");
}

void run_edge_cases() {
    test_a_platform_failure_leaves_the_state_alone();
    test_a_refused_request_does_not_leave_a_stuck_pending_entry();
    test_an_answer_after_destruction_is_dropped();
    test_refresh_picks_up_a_change_made_in_settings();
    test_a_finished_ticket_reports_its_result();
    test_the_record_bound_evicts_the_oldest();
    test_the_rationale_reaches_the_platform_unmodified();
    test_permission_names_round_trip_and_reject_typos();
    test_askable_matches_the_states_that_can_prompt();
    test_observable_cells_start_at_the_seeded_state();
    test_a_grant_publishes_once_per_flush();
    test_a_permanent_denial_publishes_as_its_own_state();
    test_an_unchanged_state_publishes_nothing();
    test_two_changes_before_one_flush_coalesce_to_one_notification();
    test_refresh_publishes_a_settings_change();
    test_a_promptless_grant_publishes();
    test_an_error_answer_publishes_nothing();
    test_multiple_subscribers_and_unsubscribe_mid_flight();
}

} // namespace permissions_test::cases

namespace permissions_test {
void run_permissions_edge_cases() {
    cases::run_edge_cases();
}
} // namespace permissions_test
