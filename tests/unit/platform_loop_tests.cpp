// SPDX-License-Identifier: MIT

// ADR-142 landing 1: the headless `hal::ManualPlatform`. It is the oracle the OS platforms are held
// to, so the loop rules are asserted here without a window, a display or a wall clock: a finite
// wait advances the manual clock and never sleeps, an infinite wait blocks until a wake, `pump(0)`
// never blocks, and system events arrive at the tick boundary in the os-events-v1 section 3 order,
// coalesced.

#include "tessera/hal/manual_platform.hpp"
#include "tessera/hal/window.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <limits>
#include <memory>
#include <thread>

namespace {

using namespace tessera::hal;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "platform_loop: " << message << "\n";
        ++failures;
    }
    return condition;
}

constexpr double kInfinity = std::numeric_limits<double>::infinity();

// A scripted loop client: the deadline it reports, how many "again" answers it gives, and how many
// times it was ticked (atomic so a test can watch it from another thread).
class ScriptedClient final : public LoopClient {
public:
    bool tick() override {
        ticks.fetch_add(1);
        if (again_budget > 0) {
            --again_budget;
            return true;
        }
        return always_again;
    }
    double next_deadline_seconds() override {
        return deadline;
    }

    std::atomic<std::size_t> ticks{0};
    std::size_t again_budget = 0;
    bool always_again = false;
    double deadline = kInfinity;
};

void count_source(void* user) noexcept {
    ++*static_cast<int*>(user);
}

void count_source_atomic(void* user) noexcept {
    static_cast<std::atomic<int>*>(user)->fetch_add(1);
}

EventSourceDesc make_source(int fd, int* runs) {
    EventSourceDesc desc;
    desc.fd = fd;
    desc.on_ready = &count_source;
    desc.user = runs;
    return desc;
}

SystemEvent system_event(OsEventType type, DisplayId display = kNoDisplayId,
                         EventReason reason = EventReason::Unspecified) {
    SystemEvent event;
    event.type = type;
    event.display = display;
    event.reason = reason;
    return event;
}
void finite_wait_advances_the_manual_clock() {
    tessera::runtime::ManualClock clock;
    ManualPlatform platform(clock);
    ScriptedClient client;
    client.deadline = 0.5;
    platform.set_client(&client);

    const PumpResult result = platform.pump(10.0);
    expect(clock.now_seconds() == 0.5, "pump returns at the client deadline");
    expect(client.ticks == 1, "the deadline pump ticks once");
    expect(result.next_deadline_seconds == 0.5, "the result reports the client's next deadline");

    // The timeout wins when it is shorter than the deadline.
    (void)platform.pump(0.125);
    expect(clock.now_seconds() == 0.625, "pump returns at its own timeout");
    expect(client.ticks == 2, "every pump ticks once");

    // A deadline that is already due polls only.
    client.deadline = 0.0;
    (void)platform.pump(5.0);
    expect(clock.now_seconds() == 0.625, "a due deadline does not wait");
}
void poll_pump_never_blocks() {
    tessera::runtime::ManualClock clock;
    ManualPlatform platform(clock, PlatformDesc{LoopMode::HostPumped, true});
    expect(platform.mode() == LoopMode::HostPumped, "the mode is kept");

    // No client and an infinite deadline: pump(0) still returns, and time does not move.
    const PumpResult empty = platform.pump(0.0);
    expect(empty.next_deadline_seconds == kInfinity, "no client reports no deadline");
    expect(clock.now_seconds() == 0.0, "pump(0) does not advance time");

    ScriptedClient client;
    platform.set_client(&client);
    const PumpResult settled = platform.pump(0.0);
    expect(client.ticks == 1, "pump(0) still ticks the client");
    expect(settled.next_deadline_seconds == kInfinity, "a settled client reports infinity");
    expect(clock.now_seconds() == 0.0, "a settled poll does not advance time");

    // A negative or NaN timeout is a poll.
    (void)platform.pump(-3.0);
    (void)platform.pump(std::numeric_limits<double>::quiet_NaN());
    expect(clock.now_seconds() == 0.0, "an invalid timeout polls");

    // Host-pumped mode has no run().
    platform.run();
    expect(client.ticks == 3, "run() is unavailable in host-pumped mode");
}
void a_pending_wake_ends_the_wait_once() {
    tessera::runtime::ManualClock clock;
    ManualPlatform platform(clock);

    platform.wake();
    platform.wake(); // a burst is one wake
    (void)platform.pump(kInfinity);
    expect(clock.now_seconds() == 0.0, "a wake before the wait is remembered, not lost");

    (void)platform.pump(0.25);
    expect(clock.now_seconds() == 0.25, "the wake was drained by the pump that consumed it");

    const WakeHandle handle = platform.wake_handle();
    expect(handle.fd == -1 && handle.os_event == nullptr, "the manual wake has no OS handle");
    expect(platform.supports_infinite_wait(), "the manual platform parks unbounded");
}
void an_infinite_wait_blocks_until_woken() {
    tessera::runtime::ManualClock clock;
    ManualPlatform platform(clock);
    std::atomic<bool> returned{false};
    std::thread loop([&] {
        (void)platform.pump(kInfinity);
        returned = true;
    });

    // Nothing may end the wait on its own. A real pause is the only way to observe "still blocked".
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    expect(!returned.load(), "no wake before wake");
    expect(clock.now_seconds() == 0.0, "an infinite wait does not advance the manual clock");

    platform.wake();
    loop.join();
    expect(returned.load(), "wake ends the infinite wait");
}
void stop_from_another_thread_ends_run() {
    tessera::runtime::ManualClock clock;
    ManualPlatform platform(clock);
    ScriptedClient client;
    platform.set_client(&client);

    std::atomic<bool> finished{false};
    std::thread loop([&] {
        platform.run();
        finished = true;
    });
    // A settled client with no wake: run() parks and does not return on its own.
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    expect(!finished.load(), "run keeps parking while settled");
    platform.stop();
    loop.join();
    expect(finished.load(), "stop() from another thread ends run()");

    // stop() is consumed by the run it ended, so the platform can run again.
    // Whether stop() lands before the loop parks or while it is parked, run() returns: a stop is
    // remembered by the wake, never lost.
    std::thread again([&] { platform.run(); });
    platform.stop();
    again.join();
    expect(client.ticks.load() >= 1, "the stopping pump still ticked the client");
}
void tick_again_is_bounded() {
    tessera::runtime::ManualClock clock;
    ManualPlatform platform(clock);
    ScriptedClient client;
    platform.set_client(&client);

    client.again_budget = 3;
    (void)platform.pump(0.0);
    expect(client.ticks == 4, "tick runs while the client answers again");

    client.ticks = 0;
    client.always_again = true;
    client.deadline = 7.0;
    const PumpResult result = platform.pump(0.0);
    expect(client.ticks == kMaxTicksPerPump,
           "one pump never runs more than kMaxTicksPerPump ticks");
    expect(result.next_deadline_seconds == 0.0, "an unsettled client reports a due deadline");
}
void sources_run_when_signalled() {
    tessera::runtime::ManualClock clock;
    ManualPlatform platform(clock);
    int runs = 0;

    expect(platform.add_source(EventSourceDesc{}) == kInvalidSourceId,
           "an empty source is refused");
    EventSourceDesc no_callback;
    no_callback.fd = 3;
    expect(platform.add_source(no_callback) == kInvalidSourceId,
           "a source without a callback is refused");
    const SourceId id = platform.add_source(make_source(3, &runs));
    expect(id != kInvalidSourceId, "a valid source registers");

    expect(platform.pump(0.0).events_dispatched == 0, "an idle source does not run");
    platform.signal_source(id);
    platform.signal_source(id);
    expect(platform.pump(kInfinity).events_dispatched == 1, "a signalled source runs once");
    expect(runs == 1 && clock.now_seconds() == 0.0,
           "the callback ran and the signal ended the park");
    expect(platform.pump(0.0).events_dispatched == 0, "the signal was consumed");

    platform.remove_source(id);
    platform.signal_source(id);
    expect(platform.pump(0.0).events_dispatched == 0, "a removed source never runs");
    expect(runs == 1, "no callback after removal");

    std::array<SourceId, kMaxLoopSources> ids{};
    for (SourceId& slot : ids) {
        slot = platform.add_source(make_source(4, &runs));
    }
    expect(platform.add_source(make_source(4, &runs)) == kInvalidSourceId,
           "a full table refuses another source");
    platform.remove_source(ids[0]);
    expect(platform.add_source(make_source(4, &runs)) != kInvalidSourceId,
           "a freed slot is reusable");
}
void system_events_arrive_ordered_and_coalesced() {
    tessera::runtime::ManualClock clock;
    ManualPlatform platform(clock);
    std::array<SystemEvent, 16> out{};

    expect(platform.poll_system_events(out) == 0, "nothing queued, nothing delivered");

    // Injected in the reverse of the delivery order.
    expect(platform.inject_system_event(system_event(OsEventType::SessionLocked)), "system");
    expect(platform.inject_system_event(system_event(OsEventType::Suspend)), "power");
    expect(platform.inject_system_event(system_event(OsEventType::ThemeChanged)), "settings");
    expect(platform.inject_system_event(system_event(OsEventType::DisplayChanged, 7)), "display");
    expect(platform.inject_system_event(system_event(OsEventType::Suspend)),
           "a power event repeats");

    const std::size_t count = platform.poll_system_events(out);
    expect(count == 5, "lifecycle-style events are never dropped, only coalescing types merge");
    expect(out[0].type == OsEventType::DisplayChanged && out[0].display == 7, "display first");
    expect(out[1].type == OsEventType::ThemeChanged, "settings second");
    expect(out[2].type == OsEventType::Suspend && out[3].type == OsEventType::Suspend,
           "power next, in arrival order");
    expect(out[4].type == OsEventType::SessionLocked, "system last");
    expect(out[2].sequence < out[3].sequence && out[0].sequence != 0,
           "events are stamped in order");
    expect(platform.poll_system_events(out) == 0, "a delivered event is delivered once");

    // Refresh-rate changes coalesce per display, keeping the newest values and a merged reason.
    SystemEvent first = system_event(OsEventType::RefreshRateChanged, 1, EventReason::Display);
    first.timestamp_ns = 10;
    SystemEvent second = system_event(OsEventType::RefreshRateChanged, 1);
    second.timestamp_ns = 20;
    expect(platform.inject_system_event(first), "first refresh");
    expect(platform.inject_system_event(system_event(OsEventType::RefreshRateChanged, 2)),
           "refresh on another display");
    expect(platform.inject_system_event(second), "second refresh");
    const std::size_t merged = platform.poll_system_events(out);
    expect(merged == 2, "same type and display collapse, another display stays");
    expect(out[0].display == 1 && out[0].timestamp_ns == 20, "the newest values win");
    expect(out[0].reason == EventReason::Display, "a later generic notification keeps the reason");
    expect(out[1].display == 2, "the other display is separate");
}

void system_event_rules() {
    tessera::runtime::ManualClock clock;
    ManualPlatform platform(clock);
    std::array<SystemEvent, 4> out{};

    expect(!platform.inject_system_event(system_event(OsEventType::WindowResized)),
           "a window event is not a system event");
    expect(!platform.inject_system_event(system_event(static_cast<OsEventType>(200))),
           "an unknown type is refused");
    expect(platform.rejected_system_events() == 2, "refusals are counted");

    SystemEvent stamped = system_event(OsEventType::Resume);
    stamped.sequence = 50;
    expect(platform.inject_system_event(stamped), "a caller-stamped event is kept");
    SystemEvent stale = system_event(OsEventType::Resume);
    stale.sequence = 50;
    expect(!platform.inject_system_event(stale), "a stale sequence is discarded");
    expect(platform.rejected_system_events() == 3, "the stale event is counted");
    expect(platform.poll_system_events(out) == 1 && out[0].sequence == 50, "only the fresh one");

    // An injection ends a park: nothing waits on an event that is already queued.
    expect(platform.inject_system_event(system_event(OsEventType::MemoryPressure)), "inject");
    (void)platform.pump(kInfinity);
    expect(clock.now_seconds() == 0.0, "an injected event wakes the loop");

    // A short output keeps the rest, ordered, for the next poll.
    (void)platform.poll_system_events(out);
    for (int index = 0; index < 6; ++index) {
        expect(platform.inject_system_event(system_event(OsEventType::Suspend)), "queue");
    }
    expect(platform.poll_system_events(out) == out.size(), "poll fills the span");
    expect(platform.poll_system_events(out) == 2, "the remainder is delivered next");

    // The ring is bounded: the oldest event is dropped and counted.
    std::array<SystemEvent, kMaxSystemEvents> big{};
    for (std::size_t index = 0; index < kMaxSystemEvents + 3; ++index) {
        expect(platform.inject_system_event(system_event(OsEventType::Suspend)), "fill");
    }
    expect(platform.dropped_system_events() == 3, "overflow drops the oldest");
    expect(platform.poll_system_events(big) == kMaxSystemEvents, "the ring holds its capacity");
}

// The leveled memory-pressure hint on the process-level path (issue #1789): SystemEvent carries the
// level, defaults to Advisory when a source cannot tell, and the platform ring preserves it.
void system_event_memory_pressure_level() {
    tessera::runtime::ManualClock clock;
    ManualPlatform platform(clock);
    std::array<SystemEvent, 4> out{};

    SystemEvent defaulted = system_event(OsEventType::MemoryPressure);
    expect(defaulted.level == MemoryPressureLevel::Advisory,
           "SystemEvent level defaults to Advisory");
    expect(platform.inject_system_event(defaulted), "the default hint queues");

    SystemEvent critical = system_event(OsEventType::MemoryPressure);
    critical.level = MemoryPressureLevel::Critical;
    expect(platform.inject_system_event(critical), "the Critical hint queues");

    SystemEvent high = system_event(OsEventType::MemoryPressure);
    high.level = MemoryPressureLevel::High;
    expect(platform.inject_system_event(high), "the High hint queues");

    expect(platform.poll_system_events(out) == 3, "all three leveled hints are delivered");
    expect(out[0].level == MemoryPressureLevel::Advisory &&
               out[1].level == MemoryPressureLevel::Critical &&
               out[2].level == MemoryPressureLevel::High,
           "each pressure event keeps its own level in poll order");
}

// ADR-142 landing 2: N windows plus a window-less service share one run(); one LoopClient tick
// drains both windows and the source callback in the same platform pump.
class CountingWindow final : public Window {
public:
    [[nodiscard]] WindowMetrics metrics() const override {
        return {};
    }
    std::size_t poll_events(std::span<WindowEvent>) override {
        ++*polls;
        return 0;
    }
    void show() override {}
    void hide() override {}
    void request_redraw() override {}
    void close() override {}

    int* polls = nullptr;
};

void n_windows_and_a_service_in_one_run() {
    tessera::runtime::ManualClock clock;
    ManualPlatform platform(clock);
    int window_polls = 0;
    platform.set_window_factory([&window_polls](const WindowDesc&) -> std::unique_ptr<Window> {
        auto window = std::make_unique<CountingWindow>();
        window->polls = &window_polls;
        return window;
    });
    std::unique_ptr<Window> first = platform.create_window(WindowDesc{});
    std::unique_ptr<Window> second = platform.create_window(WindowDesc{});
    expect(first != nullptr && second != nullptr, "the platform creates N windows");
    std::atomic<int> service_runs{0};
    EventSourceDesc service_desc;
    service_desc.fd = 5;
    service_desc.on_ready = &count_source_atomic;
    service_desc.user = &service_runs;
    const SourceId service = platform.add_source(service_desc);
    expect(service != kInvalidSourceId, "a window-less service registers as a source");

    class PollingClient final : public LoopClient {
    public:
        PollingClient(Window& first, Window& second, int& polls)
            : first_(first),
              second_(second),
              polls_(polls) {}
        bool tick() override {
            ticks.fetch_add(1);
            std::array<WindowEvent, 4> events{};
            (void)first_.poll_events(events);
            (void)second_.poll_events(events);
            ++polls_;
            return false;
        }
        double next_deadline_seconds() override {
            return kInfinity;
        }
        std::atomic<std::size_t> ticks{0};

    private:
        Window& first_;
        Window& second_;
        int& polls_;
    } client(*first, *second, window_polls);
    platform.set_client(&client);

    std::atomic<bool> finished{false};
    std::thread loop([&] {
        platform.run();
        finished = true;
    });
    platform.signal_source(service);
    while (service_runs.load() == 0 || client.ticks.load() == 0) {
        std::this_thread::yield();
    }
    platform.stop();
    loop.join();
    expect(finished.load(), "the run ended after stop");
    expect(service_runs.load() == 1, "the window-less service ran in the same run");
    expect(window_polls >= 2 * static_cast<int>(client.ticks.load()),
           "both windows were drained on every loop iteration of the run");
}

void services_and_topology() {
    tessera::runtime::ManualClock clock;
    ManualPlatform platform(clock);

    expect(platform.create_window(WindowDesc{}) == nullptr, "a headless platform has no windows");
    expect(platform.tray() == nullptr && platform.notifications() == nullptr,
           "no tray or notification host by default");

    expect(platform.clipboard().write_text("hello").has_value(), "clipboard write");
    const auto text = platform.clipboard().read_text();
    expect(text.has_value() && *text == "hello", "clipboard round trip");

    std::array<DisplayInfo, 4> shown{};
    expect(platform.displays(shown) == 0, "no topology until one is set");
    std::array<DisplayInfo, 2> topology{};
    topology[0].id = 1;
    topology[1].id = 2;
    platform.set_displays(topology);
    expect(platform.displays(shown) == 2 && shown[1].id == 2, "the topology is reported");
    std::array<DisplayInfo, 1> short_out{};
    expect(platform.displays(short_out) == 1, "a short span is truncated");

    AppearancePreference dark;
    dark.color_scheme = ColorSchemePreference::Dark;
    platform.set_appearance(dark);
    expect(platform.appearance() == dark, "the appearance snapshot is reported");

    // The window factory is the harness's hook for its own window double.
    int created = 0;
    platform.set_window_factory([&created](const WindowDesc&) -> std::unique_ptr<Window> {
        ++created;
        return nullptr;
    });
    (void)platform.create_window(WindowDesc{});
    expect(created == 1, "the factory is used");
}

} // namespace

int main() {
    finite_wait_advances_the_manual_clock();
    poll_pump_never_blocks();
    a_pending_wake_ends_the_wait_once();
    an_infinite_wait_blocks_until_woken();
    stop_from_another_thread_ends_run();
    tick_again_is_bounded();
    sources_run_when_signalled();
    system_events_arrive_ordered_and_coalesced();
    system_event_rules();
    system_event_memory_pressure_level();
    services_and_topology();
    n_windows_and_a_service_in_one_run();
    if (failures != 0) {
        tessera::testing::err() << "platform_loop: " << failures << " failure(s)\n";
        return 1;
    }
    return 0;
}
