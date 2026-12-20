// SPDX-License-Identifier: MIT
//
// ADR-142 landing 4: the observable bridge from process-level `hal::SystemEvent`s to app/services.
// No OS, no window, no clock sleep: a `ManualPlatform` is injected, a scripted `LoopClient` drains
// it at the tick boundary exactly like `WindowHost::Impl::drain_system_events`, the application
// adapter dispatches the batch, and one scheduler flush delivers the coalesced section-3-ordered
// batch to an observer. Also proves the lifecycle/pressure mapping of the process events.

#include "tessera/app/lifecycle_sink.hpp"
#include "tessera/appfw/application.hpp"
#include "tessera/appfw/lifecycle.hpp"
#include "tessera/appfw/pressure_detector.hpp"
#include "tessera/appfw/pressure_registry.hpp"
#include "tessera/appfw/service_runner.hpp"
#include "tessera/appfw/system_event_bridge.hpp"
#include "tessera/hal/manual_platform.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <array>
#include <cstddef>
#include <memory>
#include <span>
#include <vector>

namespace {

using tessera::appfw::Application;
using tessera::appfw::AppState;
using tessera::appfw::PressureDetector;
using tessera::appfw::PressureLevel;
using tessera::appfw::PressureRegistry;
using tessera::appfw::ServiceRunner;
using tessera::appfw::SystemEventBatch;
using tessera::appfw::SystemEventBridge;
using tessera::appfw::SystemEventClass;
using tessera::appfw::TypedSystemEventBatch;
using tessera::hal::DisplayId;
using tessera::hal::EventReason;
using tessera::hal::ManualPlatform;
using tessera::hal::MemoryPressureLevel;
using tessera::hal::OsEventType;
using tessera::hal::SystemEvent;
using tessera::runtime::CompletionQueue;
using tessera::runtime::ManualClock;

int g_failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "system_event_bridge: " << message << "\n";
        ++g_failures;
    }
    return condition;
}

SystemEvent make_event(OsEventType type, DisplayId display = tessera::hal::kNoDisplayId,
                       EventReason reason = EventReason::Unspecified) {
    SystemEvent event;
    event.type = type;
    event.display = display;
    event.reason = reason;
    return event;
}

struct BatchRecorder {
    std::vector<SystemEvent> events;
    int calls = 0;

    static void observe(void* context, const SystemEventBatch& batch) {
        auto* self = static_cast<BatchRecorder*>(context);
        ++self->calls;
        for (const SystemEvent& event : batch.span()) {
            self->events.push_back(event);
        }
    }
};

// Mirrors WindowHost::Impl::drain_system_events: at each platform tick, poll the process ring and
// hand the ordered batch to the application's lifecycle sink adapter.
class TickDrainClient final : public tessera::hal::LoopClient {
public:
    TickDrainClient(ManualPlatform& platform, tessera::app::LifecycleSink& sink)
        : platform_(&platform),
          sink_(&sink) {}

    bool tick() override {
        ++ticks;
        std::array<SystemEvent, 64> events{};
        const std::size_t count = platform_->poll_system_events(events);
        if (count > 0) {
            sink_->on_system_events(std::span<const SystemEvent>(events.data(), count));
        }
        return always_again;
    }
    double next_deadline_seconds() override {
        return tessera::runtime::kNoDeadline;
    }

    int ticks = 0;
    bool always_again = false;

private:
    ManualPlatform* platform_ = nullptr;
    tessera::app::LifecycleSink* sink_ = nullptr;
};

void every_event_class_reaches_the_tick_boundary_ordered_and_coalesced() {
    ManualClock clock;
    CompletionQueue queue{64};
    ServiceRunner runner(clock, queue, nullptr);
    Application application(runner);
    (void)application.launch();
    application.tick();
    auto sink = application.make_lifecycle_sink();
    expect(sink != nullptr, "the application exposes its lifecycle sink adapter");

    tessera::ui::UpdateScheduler scheduler;
    SystemEventBridge bridge(scheduler);
    application.set_system_event_bridge(&bridge);
    BatchRecorder recorder;
    auto subscription = bridge.events().subscribe(&BatchRecorder::observe, &recorder);
    expect(bridge.events().observer_count() == 1, "an observer subscribes to the bridge");

    tessera::ui::UpdateScheduler detector_scheduler;
    PressureRegistry registry(4);
    PressureDetector detector(registry, clock, detector_scheduler);
    application.set_pressure_detector(&detector);

    ManualPlatform platform(clock);
    TickDrainClient client(platform, *sink);
    platform.set_client(&client);

    // Injected in reverse of the section 3 order and mixing every class: display configuration
    // (coalescing refresh per display), appearance/settings, power, session, input device and
    // memory pressure.
    expect(platform.inject_system_event(make_event(OsEventType::SessionLocked)), "session");
    expect(platform.inject_system_event(make_event(OsEventType::Suspend)), "power suspend");
    expect(platform.inject_system_event(make_event(
               OsEventType::ThemeChanged, tessera::hal::kNoDisplayId, EventReason::System)),
           "appearance");
    SystemEvent pressure = make_event(OsEventType::MemoryPressure);
    pressure.level = MemoryPressureLevel::High;
    expect(platform.inject_system_event(pressure), "pressure hint");
    expect(platform.inject_system_event(
               make_event(OsEventType::DisplayChanged, 7, EventReason::Display)),
           "display config");
    SystemEvent refresh_first =
        make_event(OsEventType::RefreshRateChanged, 1, EventReason::Display);
    refresh_first.timestamp_ns = 10;
    SystemEvent refresh_second = make_event(OsEventType::RefreshRateChanged, 1);
    refresh_second.timestamp_ns = 20;
    expect(platform.inject_system_event(refresh_first), "first refresh");
    expect(platform.inject_system_event(
               make_event(OsEventType::RefreshRateChanged, 2, EventReason::Display)),
           "second display refresh");
    expect(platform.inject_system_event(refresh_second), "second refresh on display 1");
    expect(platform.inject_system_event(make_event(OsEventType::Resume)), "power resume");
    expect(platform.inject_system_event(make_event(OsEventType::InputDeviceChanged)),
           "input device");
    expect(platform.inject_system_event(make_event(OsEventType::ScreenOff)), "screen off");

    // The platform tick drains the ring at the boundary and the application dispatches it.
    (void)platform.pump(0.0);
    expect(client.ticks == 1, "one pump runs the tick that drains the system events");
    expect(recorder.calls == 0, "the observable notification waits for the scheduler flush");
    scheduler.flush();
    expect(recorder.calls == 1, "one flush delivers exactly one batch");
    const std::array<OsEventType, 10> expected_types = {
        OsEventType::DisplayChanged,
        OsEventType::RefreshRateChanged,
        OsEventType::RefreshRateChanged,
        OsEventType::ThemeChanged,
        OsEventType::InputDeviceChanged,
        OsEventType::Suspend,
        OsEventType::Resume,
        OsEventType::ScreenOff,
        OsEventType::SessionLocked,
        OsEventType::MemoryPressure,
    };
    expect(recorder.events.size() == expected_types.size(),
           "coalescing merges the two display-1 refreshes and keeps every other event");
    if (recorder.events.size() == expected_types.size()) {
        bool order_matches = true;
        for (std::size_t index = 0; index < expected_types.size(); ++index) {
            order_matches = order_matches && recorder.events[index].type == expected_types[index];
        }
        expect(order_matches, "the batch is in the section 3 delivery order");
        expect(recorder.events[0].display == 7 && recorder.events[0].reason == EventReason::Display,
               "the display event names its display and reason");
        expect(recorder.events[1].display == 1 && recorder.events[1].timestamp_ns == 20 &&
                   recorder.events[1].reason == EventReason::Display,
               "coalescing keeps the newest refresh values and merged reason");
        expect(recorder.events[2].display == 2, "the other display's refresh stays separate");
        expect(recorder.events[9].level == MemoryPressureLevel::High,
               "the memory-pressure level survives the batch");
    }
    // A second flush with no new events does not notify again.
    scheduler.flush();
    expect(recorder.calls == 1, "an unchanged batch does not notify");
    expect(bridge.events().get().count == 10, "the observable holds the drained batch");

    // The process events drove the app lifecycle (Suspend then Resume in one batch) and the
    // pressure detector (High hint applied on its tick).
    expect(application.state() == AppState::Active && !application.suspended(),
           "Suspend then Resume leaves the app active");
    detector.tick();
    expect(detector.level() == PressureLevel::High,
           "the MemoryPressure SystemEvent reaches the detector at its level");
}

void lifecycle_signals_from_process_events() {
    ManualClock clock;
    CompletionQueue queue{64};
    ServiceRunner runner(clock, queue, nullptr);
    Application application(runner);
    (void)application.launch();
    application.tick();
    auto sink = application.make_lifecycle_sink();
    const SystemEvent suspend = make_event(OsEventType::Suspend);
    sink->on_system_events(std::span<const SystemEvent>(&suspend, 1));
    expect(application.state() == AppState::Suspended && application.suspended(),
           "Suspend from the process stream suspends the app");
    const SystemEvent resume = make_event(OsEventType::Resume);
    sink->on_system_events(std::span<const SystemEvent>(&resume, 1));
    expect(application.state() == AppState::Active && !application.suspended(),
           "Resume from the process stream activates the app");
    const SystemEvent shutdown = make_event(OsEventType::ShutdownRequested);
    sink->on_system_events(std::span<const SystemEvent>(&shutdown, 1));
    expect(application.state() == AppState::Terminating,
           "ShutdownRequested from the process stream requests termination");
}

struct TypedRecorder {
    std::vector<SystemEvent> events;
    int calls = 0;

    static void observe(void* context, const TypedSystemEventBatch& batch) {
        auto* self = static_cast<TypedRecorder*>(context);
        ++self->calls;
        for (const SystemEvent& event : batch.span()) {
            self->events.push_back(event);
        }
    }

    [[nodiscard]] bool contains(OsEventType type) const {
        for (const SystemEvent& event : events) {
            if (event.type == type) {
                return true;
            }
        }
        return false;
    }
};

void typed_cells_hear_only_their_class_through_the_same_bridge() {
    // The mapping first: every issue-#1849 class and a representative Other.
    expect(tessera::appfw::system_event_class(OsEventType::DisplayAdded) ==
               SystemEventClass::Device,
           "DisplayAdded is a device event");
    expect(tessera::appfw::system_event_class(OsEventType::Suspend) == SystemEventClass::Power,
           "Suspend is a power event");
    expect(tessera::appfw::system_event_class(OsEventType::SessionLocked) ==
               SystemEventClass::Session,
           "SessionLocked is a session event");
    expect(tessera::appfw::system_event_class(OsEventType::RefreshRateChanged) ==
               SystemEventClass::Display,
           "RefreshRateChanged is a display event");
    expect(tessera::appfw::system_event_class(OsEventType::InputDeviceChanged) ==
               SystemEventClass::InputDevice,
           "InputDeviceChanged is an input-device event");
    expect(tessera::appfw::system_event_class(OsEventType::ThemeChanged) == SystemEventClass::Other,
           "an appearance setting has no typed cell");

    ManualClock clock;
    CompletionQueue queue{64};
    ServiceRunner runner(clock, queue, nullptr);
    Application application(runner);
    (void)application.launch();
    application.tick();
    auto sink = application.make_lifecycle_sink();
    expect(sink != nullptr, "the application exposes its lifecycle sink adapter");

    tessera::ui::UpdateScheduler scheduler;
    SystemEventBridge bridge(scheduler);
    application.set_system_event_bridge(&bridge);
    TypedRecorder devices;
    TypedRecorder power;
    TypedRecorder session;
    TypedRecorder display;
    TypedRecorder input;
    auto devices_sub = bridge.devices().subscribe(&TypedRecorder::observe, &devices);
    auto power_sub = bridge.power().subscribe(&TypedRecorder::observe, &power);
    auto session_sub = bridge.session().subscribe(&TypedRecorder::observe, &session);
    auto display_sub = bridge.display().subscribe(&TypedRecorder::observe, &display);
    auto input_sub = bridge.input_devices().subscribe(&TypedRecorder::observe, &input);

    ManualPlatform platform(clock);
    TickDrainClient client(platform, *sink);
    platform.set_client(&client);

    // One tick mixing every class plus an appearance event that has no typed cell.
    expect(platform.inject_system_event(
               make_event(OsEventType::DisplayAdded, 3, EventReason::Hotplug)),
           "display arrival");
    expect(platform.inject_system_event(make_event(OsEventType::DisplayChanged, 3)),
           "display configuration");
    expect(platform.inject_system_event(make_event(OsEventType::Suspend)), "sleep");
    expect(platform.inject_system_event(make_event(OsEventType::SessionLocked)), "lock");
    expect(platform.inject_system_event(make_event(OsEventType::InputDeviceChanged)),
           "input device");
    expect(platform.inject_system_event(make_event(OsEventType::ThemeChanged)), "appearance");
    expect(platform.inject_system_event(make_event(OsEventType::BatterySaverChanged)),
           "battery saver");

    (void)platform.pump(0.0);
    expect(client.ticks == 1, "one pump drains the process events");
    scheduler.flush();

    expect(devices.events.size() == 1 && devices.contains(OsEventType::DisplayAdded) &&
               devices.events[0].display == 3 && devices.events[0].reason == EventReason::Hotplug,
           "the device cell carries the display arrival and its reason");
    expect(display.events.size() == 1 && display.contains(OsEventType::DisplayChanged) &&
               display.events[0].display == 3,
           "the display cell carries the configuration change");
    expect(power.events.size() == 2 && power.contains(OsEventType::Suspend) &&
               power.contains(OsEventType::BatterySaverChanged),
           "the power cell carries sleep and battery saver");
    expect(session.events.size() == 1 && session.contains(OsEventType::SessionLocked),
           "the session cell carries the lock");
    expect(input.events.size() == 1 && input.contains(OsEventType::InputDeviceChanged),
           "the input-device cell carries the device change");
    expect(bridge.events().get().count == 7,
           "the generic batch still carries the full tick, including the appearance event");

    // A second flush with no new tick does not notify a cell again.
    const int power_calls = power.calls;
    scheduler.flush();
    expect(power.calls == power_calls, "an unchanged cell does not notify");

    // The next tick moves the state-like classes again; Other-only ticks leave every cell alone.
    expect(platform.inject_system_event(make_event(OsEventType::Resume)), "resume");
    expect(platform.inject_system_event(make_event(OsEventType::SessionUnlocked)), "unlock");
    (void)platform.pump(0.0);
    scheduler.flush();
    expect(power.calls == power_calls + 1 && power.contains(OsEventType::Resume),
           "the power cell hears the resume");
    expect(session.events.size() == 2 && session.contains(OsEventType::SessionUnlocked),
           "the session cell hears the unlock");

    const int devices_calls = devices.calls;
    expect(platform.inject_system_event(make_event(OsEventType::ThemeChanged)), "appearance 2");
    (void)platform.pump(0.0);
    scheduler.flush();
    expect(devices.calls == devices_calls,
           "a tick with no device event does not notify the device cell");
}

} // namespace

int main() {
    every_event_class_reaches_the_tick_boundary_ordered_and_coalesced();
    lifecycle_signals_from_process_events();
    typed_cells_hear_only_their_class_through_the_same_bridge();
    if (g_failures != 0) {
        tessera::testing::err() << "system_event_bridge: " << g_failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "system_event_bridge: ok\n";
    return 0;
}
