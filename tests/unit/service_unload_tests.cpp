// SPDX-License-Identifier: MIT
//
// `ServiceUnloadBridge` (docs/specs/heavy-memory-v1.md section 7, ADR-138 section 9.2): the
// PressureRegistry's P4 Unload rung drives `ServiceRunner::stop_service` through composition-root
// glue, while the registry itself remains unaware of the runner and never restarts anything.

#include "heavy_memory_test_support.hpp"
#include "tessera/appfw/service_pressure_bridge.hpp"
#include "tessera/appfw/service_runner.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/clock.hpp"

#include <cstdint>

namespace heavy_memory_test {

namespace appfw = tessera::appfw;
namespace runtime = tessera::runtime;

namespace {

using appfw::PressureLevel;
using appfw::PressureRegistry;
using appfw::ReclaimPriority;
using appfw::ReclaimRung;
using appfw::Service;
using appfw::ServiceRegistration;
using appfw::ServiceRunner;
using appfw::ServiceState;
using appfw::ServiceStatus;
using appfw::ServiceUnloadBridge;
using appfw::StartContext;
using appfw::StopContext;
using runtime::CompletionQueue;
using runtime::ManualClock;
using runtime::Task;

struct UnloadableService : Service {
    static constexpr auto kServiceId = appfw::service_id("tessera.test.Unloadable");

    Task<ServiceStatus> start(StartContext& ctx) override {
        return run_start(ctx, *this);
    }
    Task<void> stop(StopContext& ctx) override {
        return run_stop(ctx, *this);
    }
    static Task<ServiceStatus> run_start(StartContext, UnloadableService& self) {
        ++self.starts;
        self.live_bytes = 512;
        co_return ServiceStatus::Ok;
    }
    static Task<void> run_stop(StopContext, UnloadableService& self) {
        ++self.stops;
        self.live_bytes = 0;
        co_return;
    }

    int starts = 0;
    int stops = 0;
    std::uint64_t live_bytes = 512;
};

void drain(CompletionQueue& queue) {
    std::size_t executed = 0;
    while (!queue.empty() && executed < 256) {
        executed += queue.run(1);
    }
}

void unload_rung_drives_stop_service() {
    note_case("bridge: PressureRegistry Unload drives runner.stop_service, no auto-restart");
    ManualClock clock;
    CompletionQueue queue(64);
    ServiceRunner runner(clock, queue, nullptr);

    UnloadableService service;
    ServiceRegistration registration;
    registration.id = UnloadableService::kServiceId;
    registration.priority = ReclaimPriority::P4;
    registration.restartable = true;
    expect(runner.add(registration, service).has_value(), "the P4 service registers");
    expect(runner.prepare().has_value(), "the runner prepares");
    expect(runner.begin_start(), "the runner starts");
    drain(queue);
    expect(runner.state_of(UnloadableService::kServiceId) == ServiceState::Started,
           "the service starts");

    PressureRegistry registry(4);
    std::uint64_t delegated_rungs = 0;
    ServiceUnloadBridge bridge(
        runner, UnloadableService::kServiceId, "unloadable",
        [&service] { return service.live_bytes; },
        [&delegated_rungs](ReclaimRung rung) {
            ++delegated_rungs;
            (void)rung;
            return std::uint64_t{0};
        });
    expect(bridge.attach(registry), "the composition-root bridge registers its sink");
    expect(registry.sink_count() == 1, "one P4 sink is registered");

    // Critical unloads on the first pass; the registry calls the sink, the sink calls the runner.
    const auto relief = registry.relieve(PressureLevel::Critical, 512);
    expect(relief.sinks_asked == 1, "the P4 sink was asked at Critical");
    expect(bridge.unload_requests() == 1, "the Unload rung reached the bridge once");
    expect(bridge.stop_accepted() == 1 && bridge.stop_refused() == 0,
           "the bridge's stop_service call was accepted");
    expect(delegated_rungs == 0, "Critical P4 did not delegate a lower rung");
    expect(runner.state_of(UnloadableService::kServiceId) == ServiceState::Stopping,
           "the service entered Stopping synchronously");
    expect(service.stops == 0, "relieve does not run stop() inline; the queue advances it");
    drain(queue);
    expect(service.stops == 1, "draining the queue ran the service stop");
    expect(runner.state_of(UnloadableService::kServiceId) == ServiceState::Stopped,
           "the service reaches Stopped");
    expect(service.live_bytes == 0, "the live-bytes query now reports the unload");
    expect(runner.phase() == appfw::ServicePhase::Running, "the runner itself is still Running");
    expect(service.starts == 1, "nothing restarts automatically when pressure clears");

    // The app restarts explicitly; a High need that the first pass cannot satisfy unloads on the
    // second pass (P4 matrix row), again driving stop_service through the bridge.
    expect(runner.restart_service(UnloadableService::kServiceId).has_value(),
           "the app decides to restart the service");
    drain(queue);
    expect(service.starts == 2 && service.live_bytes == 512, "the explicit restart reloaded it");
    const auto high = registry.relieve(PressureLevel::High, 512);
    expect(delegated_rungs == 1, "High first pass delegated PauseAndRelease to the service");
    expect(high.sinks_asked == 2, "the High second pass asked the sink again");
    expect(bridge.unload_requests() == 2, "the second-pass Unload drove a second stop");
    expect(runner.state_of(UnloadableService::kServiceId) == ServiceState::Stopping,
           "the second unload is stopping the restarted service");
    drain(queue);
    expect(runner.state_of(UnloadableService::kServiceId) == ServiceState::Stopped,
           "the second unload completes");

    // A bridge callback that reaches stop_service on an already-stopped service records the
    // refusal as a value; it never throws or restarts.
    (void)bridge.relieve(ReclaimRung::Unload);
    expect(bridge.stop_refused() == 1 &&
               bridge.last_stop_error() == appfw::ServiceErrorCode::InvalidState,
           "a redundant unload records the refusal error value");

    bridge.detach();
    expect(!bridge.attached() && registry.sink_count() == 0, "detach removes the sink");
    (void)registry.relieve(PressureLevel::Critical);
    expect(bridge.unload_requests() == 3, "a detached bridge is never called again");
}

} // namespace

void run_service_unload_cases() {
    unload_rung_drives_stop_service();
}

} // namespace heavy_memory_test
