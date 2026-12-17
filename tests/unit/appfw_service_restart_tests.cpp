// SPDX-License-Identifier: MIT
//
// ADR-138 section 9.2 / issue #1788: per-service stop_service/restart_service for restartable
// optional services, P4 registration rules, admission re-run on restart, and the availability
// handle components use to observe a stopped service as absent. Deterministic under ManualClock
// and a hand-drained CompletionQueue.

#include "appfw_test_services.hpp"
#include "tessera/appfw/memory_admission.hpp"
#include "tessera/appfw/service_availability.hpp"
#include "tessera/appfw/service_context.hpp"
#include "tessera/appfw/service_runner.hpp"

namespace appfw_test {

using tessera::appfw::MemoryDeclaration;
using tessera::appfw::ReclaimPriority;
using tessera::appfw::ResourceAdmission;
using tessera::appfw::ResourceAdmissionConfig;
using tessera::appfw::ServiceAvailability;
using tessera::appfw::ServiceContext;
using tessera::appfw::ServiceErrorCode;
using tessera::appfw::ServiceId;
using tessera::appfw::ServiceRegistration;
using tessera::appfw::ServiceRunner;
using tessera::appfw::ServiceRunnerConfig;
using tessera::appfw::ServiceState;
using tessera::runtime::ManualClock;

namespace {

ServiceRegistration p4_registration(ServiceId id, std::span<const ServiceId> depends = {}) {
    ServiceRegistration registration;
    registration.id = id;
    registration.depends_on = depends;
    registration.priority = ReclaimPriority::P4;
    registration.restartable = true;
    return registration;
}

MemoryDeclaration admission_declaration(std::uint64_t essential) {
    MemoryDeclaration declaration;
    declaration.essential_bytes = essential;
    declaration.priority = ReclaimPriority::P4;
    declaration.restartable = true;
    return declaration;
}

} // namespace

int run_restart_tests() {
    const int before = g_failures;

    // --- stop, restart, direct restart, and deadline abandonment ---------------------------------
    {
        ManualClock clock;
        CompletionQueue queue(64);
        ServiceRunner runner(clock, queue, nullptr);
        FakeService heavy("heavy");
        expect(runner.add(p4_registration(Store::kServiceId), heavy).has_value(),
               "a P4 restartable optional service registers");
        expect(runner.prepare().has_value(), "the runner prepares");
        expect(runner.begin_start(), "the runner starts");
        pump(queue);
        expect(runner.state_of(Store::kServiceId) == ServiceState::Started,
               "the P4 service starts");

        const auto stopped = runner.stop_service(Store::kServiceId);
        expect(stopped.has_value(), "stop_service accepts a Started restartable optional service");
        expect(runner.state_of(Store::kServiceId) == ServiceState::Stopping,
               "stop_service moves the state to Stopping immediately");
        expect(runner.sequence_active(), "the per-service stop is an active operation");
        expect(runner.phase() == tessera::appfw::ServicePhase::Running,
               "the runner phase stays Running during a per-service stop");
        pump(queue);
        expect(runner.state_of(Store::kServiceId) == ServiceState::Stopped,
               "draining the queue reaches Stopped");
        expect(runner.stats().stopped == 1, "the per-service stop is counted");
        expect(!runner.sequence_active(), "the per-service operation is idle once Stopped");
        expect(runner.phase() == tessera::appfw::ServicePhase::Running,
               "the runner stays Running after a per-service stop");

        const auto restarted = runner.restart_service(Store::kServiceId);
        expect(restarted.has_value(), "restart_service accepts a Stopped service");
        pump(queue);
        expect(runner.state_of(Store::kServiceId) == ServiceState::Started,
               "restart starts the service again");
        expect(runner.stats().started == 2, "the restart start is counted");
        expect(heavy.events.size() == 3 && heavy.events[0] == "start:heavy" &&
                   heavy.events[1] == "stop:heavy" && heavy.events[2] == "start:heavy",
               "the service saw start, stop, start in order");

        const auto direct = runner.restart_service(Store::kServiceId);
        expect(direct.has_value(), "restart_service accepts a Started service");
        expect(runner.state_of(Store::kServiceId) == ServiceState::Stopping,
               "restarting a running service stops it first");
        pump(queue);
        expect(runner.state_of(Store::kServiceId) == ServiceState::Started,
               "the stop-then-start restart ends Started");
        expect(heavy.events.size() == 5 && heavy.events[3] == "stop:heavy" &&
                   heavy.events[4] == "start:heavy",
               "the direct restart ran stop then start");

        expect(runner.stop_service(Store::kServiceId).has_value(), "stop it again");
        pump(queue);
        expect(!runner.stop_service(Store::kServiceId).has_value(),
               "stopping an already Stopped service is an error value");
        expect(runner.stop_service(Store::kServiceId).error().code ==
                   ServiceErrorCode::InvalidState,
               "the refusal reports InvalidState");
    }

    // --- stop deadline overrun: Abandoned is terminal --------------------------------------------
    {
        ManualClock clock;
        CompletionQueue queue(64);
        ServiceRunnerConfig config;
        config.per_service_stop_deadline_seconds = 0.5;
        ServiceRunner runner(clock, queue, nullptr, config);
        HangingStopService hung;
        expect(runner.add(p4_registration(Store::kServiceId), hung).has_value(),
               "register the hanging-stop P4 service");
        expect(runner.prepare().has_value(), "prepare it");
        expect(runner.begin_start(), "start it");
        pump(queue);
        expect(hung.started, "it reached Started before stopping");
        expect(runner.stop_service(Store::kServiceId).has_value(), "ask it to stop");
        pump(queue);
        expect(runner.state_of(Store::kServiceId) == ServiceState::Stopping,
               "the hanging stop is in flight");
        clock.advance(0.6);
        runner.tick();
        expect(runner.state_of(Store::kServiceId) == ServiceState::Abandoned,
               "a stop past its deadline is Abandoned");
        expect(!runner.sequence_active(), "the abandoned per-service stop ended");
        const auto retry = runner.restart_service(Store::kServiceId);
        expect(!retry.has_value(), "Abandoned stays terminal for this run");
        expect(retry.error().code == ServiceErrorCode::InvalidState,
               "restart after Abandoned reports InvalidState");
    }

    // --- refusals: required, non-restartable, unknown, and malformed P4 declarations -------------
    {
        ManualClock clock;
        CompletionQueue queue(64);
        ServiceRunner runner(clock, queue, nullptr);
        FakeService required("required");
        FakeService plain("plain");
        auto required_registration = p4_registration(Store::kServiceId);
        required_registration.required = true;
        expect(runner.add(required_registration, required).has_value(),
               "a required restartable service may still be registered");
        ServiceRegistration plain_registration;
        plain_registration.id = Mail::kServiceId;
        expect(runner.add(plain_registration, plain).has_value(),
               "a non-restartable P1 service registers");
        expect(runner.prepare().has_value(), "prepare the mixed graph");
        expect(runner.begin_start(), "start the mixed graph");
        pump(queue);

        const auto stop_required = runner.stop_service(Store::kServiceId);
        expect(!stop_required.has_value(), "a required service cannot be stopped individually");
        expect(stop_required.error().code == ServiceErrorCode::RequiredService,
               "the refusal reports RequiredService");
        const auto restart_required = runner.restart_service(Store::kServiceId);
        expect(!restart_required.has_value() &&
                   restart_required.error().code == ServiceErrorCode::RequiredService,
               "a required service cannot be restarted individually");
        const auto stop_plain = runner.stop_service(Mail::kServiceId);
        expect(!stop_plain.has_value(), "a non-restartable service cannot be stopped");
        expect(stop_plain.error().code == ServiceErrorCode::NotRestartable,
               "the refusal reports NotRestartable");
        expect(runner.restart_service(Mail::kServiceId).error().code ==
                   ServiceErrorCode::NotRestartable,
               "a non-restartable service cannot be restarted");
        const auto unknown = runner.stop_service(UnknownId::kServiceId);
        expect(!unknown.has_value() && unknown.error().code == ServiceErrorCode::UnknownService,
               "an unknown id reports UnknownService");

        ServiceRunner bad(clock, queue, nullptr);
        FakeService malformed("malformed");
        ServiceRegistration bad_registration = p4_registration(Store::kServiceId);
        bad_registration.restartable = false;
        const auto refused = bad.add(bad_registration, malformed);
        expect(!refused.has_value() &&
                   refused.error().code == ServiceErrorCode::InvalidRegistration,
               "P4 without the restartable opt-in is refused at add");
    }

    // --- a P4/restartable service with a dependent is a prepare() error --------------------------
    {
        ManualClock clock;
        CompletionQueue queue(64);
        ServiceRunner runner(clock, queue, nullptr);
        FakeService heavy("heavy");
        FakeService consumer("consumer");
        const ServiceId needs_heavy[] = {Store::kServiceId};
        expect(runner.add(p4_registration(Store::kServiceId), heavy).has_value(),
               "register the P4 dependency");
        ServiceRegistration dependent;
        dependent.id = Mail::kServiceId;
        dependent.depends_on = needs_heavy;
        expect(runner.add(dependent, consumer).has_value(), "register its dependent");
        const auto prepared = runner.prepare();
        expect(!prepared.has_value(), "a P4 service with a dependent fails prepare");
        expect(prepared.error().code == ServiceErrorCode::HasDependents,
               "the failure reports HasDependents");
        expect(prepared.error().service == Store::kServiceId &&
                   prepared.error().dependency == Mail::kServiceId,
               "the error names both endpoints");
        expect(!runner.prepared(), "the failed prepare leaves the runner unprepared");
    }

    // --- restart re-runs admission; a refusal is the service's Failed start, not an app failure
    // ---
    {
        ManualClock clock;
        CompletionQueue queue(64);
        ResourceAdmission admission(ResourceAdmissionConfig{.essential_capacity_bytes = 64,
                                                            .envelope_capacity_bytes = 256});
        ServiceRunnerConfig config;
        config.admission = &admission;
        ServiceRunner runner(clock, queue, nullptr, config);
        FakeService heavy("heavy");
        ServiceRegistration registration = p4_registration(Store::kServiceId);
        registration.admission_name = "tessera.test.heavy";
        registration.admission_declaration = admission_declaration(64);
        expect(runner.add(registration, heavy).has_value(),
               "register the admission-tracked service");
        expect(runner.prepare().has_value(), "prepare it");
        expect(runner.begin_start(), "start it");
        pump(queue);
        expect(runner.state_of(Store::kServiceId) == ServiceState::Started,
               "the initial start admits and runs");
        expect(admission.admitted_count() == 1, "the runner admitted the service");
        expect(admission.essential_headroom_bytes() == 0, "the essential wall is full");

        expect(runner.stop_service(Store::kServiceId).has_value(), "stop the service");
        pump(queue);
        expect(runner.state_of(Store::kServiceId) == ServiceState::Stopped, "it is Stopped");
        expect(admission.admitted_count() == 0, "the stop released its admission");

        auto blocker = admission.admit("blocker", admission_declaration(64));
        expect(blocker.has_value(), "another service takes the freed essential capacity");
        const auto refused = runner.restart_service(Store::kServiceId);
        expect(refused.has_value(), "an admission refusal is an accepted restart request");
        expect(runner.state_of(Store::kServiceId) == ServiceState::Failed,
               "the refusal becomes the service's Failed start");
        expect(runner.phase() == tessera::appfw::ServicePhase::Running,
               "the runner phase stays Running");
        expect(!runner.required_failure(), "an optional P4 refusal is not a required failure");
        expect(runner.stats().failed == 1, "the refused restart is counted as a failed start");
        expect(heavy.events.size() == 2, "the refused start never invoked start()");

        blocker->release();
        const auto retry = runner.restart_service(Store::kServiceId);
        expect(retry.has_value(), "a Failed service may retry its restart");
        pump(queue);
        expect(runner.state_of(Store::kServiceId) == ServiceState::Started,
               "after the wall frees, the restart admits and starts");
        expect(admission.admitted_count() == 1, "the retried admission is held");
        expect(heavy.events.size() == 3 && heavy.events[2] == "start:heavy",
               "the service started on the successful retry");
    }

    // --- useService availability: stopped P4 service reads unavailable/absent --------------------
    {
        ManualClock clock;
        CompletionQueue queue(64);
        ServiceAvailability availability;
        ServiceContext scope;
        Store store;
        expect(scope.provide<Store>(store, &availability).has_value(),
               "the provided entry carries the availability cell");
        expect(scope.freeze().has_value(), "freeze the scope");

        ServiceRunner runner(clock, queue, &scope);
        FakeService heavy("heavy");
        ServiceRegistration registration = p4_registration(Store::kServiceId);
        registration.availability = &availability;
        expect(runner.add(registration, heavy).has_value(), "register with the availability cell");
        expect(runner.prepare().has_value(), "prepare the availability graph");
        expect(runner.begin_start(), "start it");
        pump(queue);
        expect(availability.available(), "Started publishes available");
        expect(scope.find<Store>() == &store, "find resolves while the service is available");
        expect(scope.handle<Store>().available() && scope.handle<Store>().get() == &store,
               "the handle reports the service");
        expect(scope.available(Store::kServiceId), "available(id) agrees");
        expect(scope.contains(Store::kServiceId),
               "contains still reports the registered provider for startup validation");

        expect(runner.stop_service(Store::kServiceId).has_value(), "stop the available service");
        expect(!availability.available(), "Stopping publishes unavailable immediately");
        expect(scope.find<Store>() == nullptr, "find returns null while the service is stopping");
        expect(!scope.handle<Store>().available() && scope.handle<Store>().get() == nullptr,
               "the may-be-absent handle reports unavailable");
        expect(!scope.available(Store::kServiceId), "available(id) is false while stopping");
        pump(queue);
        expect(runner.state_of(Store::kServiceId) == ServiceState::Stopped, "it reaches Stopped");
        expect(!availability.available(), "Stopped stays unavailable");

        expect(runner.restart_service(Store::kServiceId).has_value(), "restart the service");
        pump(queue);
        expect(availability.available(), "Started publishes available again");
        expect(scope.find<Store>() == &store, "find resolves again after restart");
        expect(scope.handle<Store>().available(), "the handle is available after restart");

        // A second failure mode: a refused admission leaves the service unavailable.
        ServiceRunner refuser(clock, queue, nullptr);
        ServiceAvailability refused_cell;
        ServiceRegistration refused_registration = p4_registration(Mail::kServiceId);
        refused_registration.availability = &refused_cell;
        FakeService refused("refused");
        expect(refuser.add(refused_registration, refused).has_value(),
               "register another P4 service");
        expect(refuser.prepare().has_value(), "prepare it");
        expect(refuser.begin_start(), "start it");
        pump(queue);
        expect(refused_cell.available(), "the second service starts available");
        expect(refuser.stop_service(Mail::kServiceId).has_value(), "stop it");
        pump(queue);
        expect(!refused_cell.available(), "its stopped state is unavailable");
    }

    // --- wrong-phase / wrong-state refusals ------------------------------------------------------
    {
        ManualClock clock;
        CompletionQueue queue(64);
        ServiceRunner runner(clock, queue, nullptr);
        FakeService heavy("heavy");
        expect(runner.add(p4_registration(Store::kServiceId), heavy).has_value(), "register it");
        expect(!runner.stop_service(Store::kServiceId).has_value(),
               "an unprepared runner refuses stop_service");
        expect(runner.prepare().has_value(), "prepare it");
        const auto before_start = runner.restart_service(Store::kServiceId);
        expect(!before_start.has_value() &&
                   before_start.error().code == ServiceErrorCode::InvalidState,
               "a Registered service cannot be restarted");
        expect(runner.begin_start(), "start it");
        pump(queue);
        expect(runner.stop_service(Store::kServiceId).has_value(), "begin the stop");
        const auto while_stopping = runner.stop_service(Store::kServiceId);
        expect(!while_stopping.has_value() &&
                   while_stopping.error().code == ServiceErrorCode::InvalidState,
               "a second operation while one is in flight is refused");
        expect(!runner.begin_stop(),
               "the whole-runner stop is refused while a per-service op runs");
        pump(queue);
        expect(runner.state_of(Store::kServiceId) == ServiceState::Stopped, "the stop completes");
        expect(runner.begin_stop(), "the whole-runner stop can run after a per-service stop");
        pump(queue);
        expect(runner.phase() == tessera::appfw::ServicePhase::Stopped,
               "the whole-runner stop reaches Stopped");
        expect(runner.state_of(Store::kServiceId) == ServiceState::Stopped,
               "a per-service-stopped service stays Stopped through shutdown");
    }

    return g_failures - before;
}

} // namespace appfw_test
