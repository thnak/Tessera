// SPDX-License-Identifier: MIT

// ADR-142 landing 2: the Web platform is HostPumped and browser-driven. These assertions pin the
// platform contract with fake page imports, without Emscripten: run() is unavailable, pump never
// blocks, a settled page holds neither a frame callback nor a timer, a wake asks for one coalesced
// frame, and a timer deadline arms one wake_after.

#include "tessera/testing/err_stream.hpp"
#include "web_host.hpp"
#include "web_platform.hpp"

#include <array>
#include <limits>

namespace {

using tessera::hal::LoopClient;
using tessera::hal::LoopMode;
using tessera::hal::PlatformDesc;
using tessera::runtime::kNoDeadline;

namespace web = tessera::hal::web;

int g_failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "web_platform: " << message << "\n";
        ++g_failures;
    }
}

struct FakePage {
    int frame_requests = 0;
    int timer_requests = 0;
    double last_timer_seconds = -1.0;
};

web::WebHostCallbacks callbacks_for(FakePage& page) {
    web::WebHostCallbacks callbacks;
    callbacks.user = &page;
    callbacks.request_frame = [](void* user) { ++static_cast<FakePage*>(user)->frame_requests; };
    callbacks.wake_after = [](void* user, double seconds) {
        auto* target = static_cast<FakePage*>(user);
        ++target->timer_requests;
        target->last_timer_seconds = seconds;
    };
    return callbacks;
}

class ScriptedClient final : public LoopClient {
public:
    bool tick() override {
        ++ticks;
        return always_again;
    }
    double next_deadline_seconds() override {
        return deadline;
    }

    int ticks = 0;
    bool always_again = false;
    double deadline = kNoDeadline;
};

} // namespace

int main() {
    FakePage page;
    web::WebPlatform platform(callbacks_for(page), PlatformDesc{LoopMode::Owned, false});
    expect(platform.mode() == LoopMode::HostPumped, "the web platform is always HostPumped");
    expect(!platform.supports_infinite_wait(), "a host-pumped platform never parks unbounded");
    expect(platform.create_window(tessera::hal::WindowDesc{}) == nullptr,
           "the browser has no platform-created windows");

    ScriptedClient settled;
    platform.set_client(&settled);
    const auto idle = platform.pump(0.0);
    expect(settled.ticks == 1, "pump ticks the client");
    expect(idle.events_dispatched == 0 && idle.next_deadline_seconds == kNoDeadline,
           "a settled client reports no deadline");
    expect(page.frame_requests == 0 && page.timer_requests == 0,
           "a settled page holds neither a frame callback nor a timer");
    expect(!platform.callback_outstanding(), "no callback is outstanding while parked");

    // The platform's run() is not available: it must not tick or block.
    platform.run();
    expect(settled.ticks == 1, "run() does nothing in host-pumped mode");

    // A wake asks the page for one frame; a burst coalesces.
    platform.wake();
    platform.wake();
    expect(page.frame_requests == 1, "a wake burst requests one frame");
    expect(platform.callback_outstanding(), "the requested frame is outstanding");
    (void)platform.pump(0.0);
    expect(page.frame_requests == 1 && !platform.callback_outstanding(),
           "the frame callback consumes the request once");

    // Pending work (a client that keeps answering "again") requests the next frame instead of
    // parking, and the scheduler's coalescing still holds.
    settled.always_again = true;
    (void)platform.pump(0.0);
    expect(page.frame_requests == 2 && platform.callback_outstanding(),
           "work that answers again requests the next frame");
    settled.always_again = false;
    (void)platform.pump(0.0);
    expect(page.frame_requests == 2, "the follow-up settled pump requests nothing");

    // A due timer requests a frame; a future one arms one timeout and no frame.
    settled.deadline = 0.0;
    (void)platform.pump(0.0);
    expect(page.frame_requests == 3 && page.timer_requests == 0,
           "a due deadline asks for a frame now");
    (void)platform.pump(0.0);
    settled.deadline = 0.25;
    (void)platform.pump(0.0);
    expect(page.frame_requests == 4 && page.timer_requests == 1 && page.last_timer_seconds == 0.25,
           "a future deadline arms one timeout and no frame");
    settled.deadline = kNoDeadline;
    (void)platform.pump(0.0);

    // System events (ADR-142 landing 4): injection queues through the shared ring, wakes the page
    // for one frame, and poll delivers coalesced section-3 order.
    {
        tessera::hal::SystemEvent display;
        display.type = tessera::hal::OsEventType::DisplayChanged;
        display.display = 3;
        tessera::hal::SystemEvent suspend;
        suspend.type = tessera::hal::OsEventType::Suspend;
        std::array<tessera::hal::SystemEvent, 8> drained{};
        const int frames_before = page.frame_requests;
        expect(platform.inject_system_event(suspend), "web inject accepts a system event");
        expect(platform.inject_system_event(display), "web inject accepts a display event");
        expect(page.frame_requests == frames_before + 1,
               "a system-event injection asks the page for one frame");
        expect(platform.poll_system_events(drained) == 2 &&
                   drained[0].type == tessera::hal::OsEventType::DisplayChanged &&
                   drained[1].type == tessera::hal::OsEventType::Suspend,
               "web poll delivers the section-3 order");
        expect(drained[0].sequence != 0 && drained[0].sequence == 2 &&
                   drained[1].sequence == 1,
               "web poll stamps sequences at injection and orders by category");
        (void)platform.pump(0.0);
        expect(!platform.callback_outstanding(),
               "the injected frame callback is consumed by the next pump");
        tessera::hal::SystemEvent window_event;
        window_event.type = tessera::hal::OsEventType::WindowResized;
        expect(!platform.inject_system_event(window_event),
               "web inject refuses a window-path event");
    }

    // Hidden pages request nothing; showing answers the remembered wake with one frame.
    expect(!platform.set_visible(false), "hiding requests nothing");
    const int hidden_requests = page.frame_requests;
    platform.wake();
    expect(page.frame_requests == hidden_requests, "a wake while hidden requests nothing");
    expect(platform.set_visible(true), "showing requests one repaint frame");
    expect(page.frame_requests == hidden_requests + 1, "exactly one frame for the transition");
    expect(!platform.set_visible(true), "visible to visible does not request another frame");

    // The app frame-step bridge shares the same scheduler: an idle result parks, a future timer
    // arms wake_after, and a busy result requests another callback.
    struct StepState {
        bool busy = false;
        double timer = kNoDeadline;
        int calls = 0;
    } step;
    platform.set_frame_step(
        [](void* user, double) {
            auto* state = static_cast<StepState*>(user);
            ++state->calls;
            web::WebFrameResult result;
            result.tick.idle = !state->busy;
            result.timer_wait_seconds = state->timer;
            return result;
        },
        &step);
    step.timer = 0.5;
    (void)platform.pump(0.0);
    expect(page.frame_requests == hidden_requests + 1 && page.timer_requests == 2 &&
               page.last_timer_seconds == 0.5,
           "an idle frame with a future timer arms one timer and no frame");
    step.busy = true;
    (void)platform.pump(0.0);
    expect(page.frame_requests == hidden_requests + 2, "a busy frame requests the next frame");
    expect(step.calls == 2, "the frame step ran once per pump");
    platform.set_client(nullptr);
    platform.set_frame_step(nullptr, nullptr);

    // The host's requestAnimationFrame callback is the platform's pump body.
    web::WebHost host(callbacks_for(page));
    expect(host.platform().mode() == LoopMode::HostPumped,
           "the web host exposes its HostPumped platform");

    if (g_failures != 0) {
        tessera::testing::err() << "web_platform: " << g_failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "web_platform: ok\n";
    return 0;
}
