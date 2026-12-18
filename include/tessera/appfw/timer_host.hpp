// SPDX-License-Identifier: MIT
//
// `TimerHost`: the timers a component's `useEffect` starts with `setTimeout` / `setInterval`
// (ADR-104, issue #1526). It is a service a compiled component requires (ADR-050 section 3.1), so
// the composition root provides one and startup validation names a component that needs it.
//
// What it owns, and why:
//
//   * no timers of its own: every deadline is a one-shot or periodic entry in the loop's
//     `runtime::TimerQueue`, the layer-0 wake source, so a static UI still parks until the next
//     deadline and an idle app presents nothing (ADR-019);
//   * the clock the deadlines are measured on. A `ManualClock` makes a timer test exact, and
//   nothing
//     here reads a wall clock;
//   * a `TimerSlot` per timer *call site*, held by the component. Arming a slot that is already
//   armed
//     restarts it, so an effect that re-runs never leaves the previous run's timer behind;
//     disarming is idempotent, so the generated cleanup, the deps-change path and unmount can all
//     call it.
//
// The queue's own rules apply unchanged: a `Suspended` app pauses the queue
// (`BackgroundCoordinator`), and a periodic timer that missed several periods fires once. A host
// also owns a surface pause gate (`set_paused`, ADR-104 follow-up 4): when the surface a host
// belongs to is hidden or occluded its timers hold their deadline and wake nothing until the
// surface is visible again; a timer armed with `keep_alive` ignores the surface pause.
//
// Allocation: arming copies the callback into the queue (a `std::function`), so it may allocate
// once per arm; firing and disarming allocate nothing. Arming is an effect-run event, never a frame
// path.

#pragma once

#include "tessera/appfw/service_id.hpp"
#include "tessera/runtime/timer_queue.hpp"

#include <functional>

namespace tessera::runtime {
class Clock;
}

namespace tessera::hal {
class Platform;
}

namespace tessera::appfw {

// A repeating timer never fires faster than this. A page that asks for less is asking for a frame
// driver, which ADR-090 rejects (CSS transitions and `useAnimatedValue` own that), and a sub-frame
// period would wake the loop without anything to show.
inline constexpr double kMinTimerIntervalMs = 50.0;

// The queue entry one timer call site owns. `armed` records that `id` was scheduled; a one-shot
// timer that has fired leaves it set, which is harmless because a stale `TimerId` is a no-op to
// cancel (the queue's generation check).
struct TimerSlot {
    runtime::TimerId id{};
    bool armed = false;
};

class TimerHost {
public:
    static constexpr ServiceId kServiceId = service_id("tessera.timers");

    // The clock, timer queue and platform are borrowed and must outlive the host and every timer
    // armed through it. The platform is the process loop the timers wake through (ADR-142); null
    // keeps a host outside any platform (standalone tests).
    TimerHost(runtime::Clock& clock, runtime::TimerQueue& timers,
              hal::Platform* platform = nullptr) noexcept;
    // A per-surface host sharing `parent`'s clock and timer queue with its own surface pause gate
    // (a window's `WindowHost::services()` provides one; ADR-104 follow-up 4). The parent must
    // outlive this host and the queue.
    explicit TimerHost(TimerHost& parent) noexcept;

    // Drops every timer still bound to this host's gate, so a host destroyed before its timers are
    // disarmed leaves no callback behind on the shared queue.
    ~TimerHost();

    TimerHost(const TimerHost&) = delete;
    TimerHost& operator=(const TimerHost&) = delete;
    TimerHost(TimerHost&&) = delete;
    TimerHost& operator=(TimerHost&&) = delete;

    // Fires `callback` once, `delay_ms` from now on the host clock. A negative delay is zero.
    // Restarts the slot when it is armed. False (slot left disarmed) for a non-finite delay or a
    // full queue. `keep_alive` opts the timer out of the surface pause.
    bool arm_timeout(TimerSlot& slot, double delay_ms, std::function<void()> callback,
                     bool keep_alive = false);

    // Fires `callback` every `period_ms`, the first time one period from now. The period is clamped
    // up to `kMinTimerIntervalMs`. Restarts the slot when it is armed. False (slot left disarmed)
    // for a non-finite period or a full queue. `keep_alive` opts the timer out of the surface
    // pause.
    bool arm_interval(TimerSlot& slot, double period_ms, std::function<void()> callback,
                      bool keep_alive = false);

    // Pauses/resumes this host's surface gate. A paused timer keeps its deadline and fires on the
    // next due tick after resume; a `keep_alive` timer is unaffected.
    void set_paused(bool paused) noexcept {
        gate_.set_paused(paused);
    }
    [[nodiscard]] bool paused() const noexcept {
        return gate_.paused();
    }

    // Cancels the slot's timer. Idempotent; a slot that never armed, or whose one-shot already
    // fired, is a no-op.
    void disarm(TimerSlot& slot) noexcept;

    [[nodiscard]] runtime::Clock& clock() const noexcept {
        return *clock_;
    }
    [[nodiscard]] hal::Platform* platform() const noexcept {
        return platform_;
    }

    // The value `useNow` reads (issue #1611): whole milliseconds, `floor(clock seconds * 1000)`
    // plus the epoch offset. With the offset left at 0 it is the host clock's own (monotonic)
    // scale; the composition root anchors it to the Unix epoch once with `set_epoch_offset_ms`, so
    // a relative time ("3 min ago") compares it with a calendar instant. Reads the injected clock
    // only: under a `ManualClock` it is exact, and it never jumps when the wall clock is corrected
    // later.
    [[nodiscard]] double now_ms() const noexcept;

    // Milliseconds added to the host clock's scale by `now_ms`. A root computes it once as
    // `unix_ms_now - floor(clock.now_seconds() * 1000)` (`system_epoch_offset_ms` does that from
    // the system clock); a test passes a fixed value. A non-finite offset is ignored.
    void set_epoch_offset_ms(double offset_ms) noexcept;
    [[nodiscard]] double epoch_offset_ms() const noexcept {
        return epoch_offset_ms_;
    }

private:
    runtime::Clock* clock_;
    runtime::TimerQueue* timers_;
    runtime::TimerGate gate_;
    hal::Platform* platform_ = nullptr;
    double epoch_offset_ms_ = 0.0;
};

// The offset that anchors `clock` to the Unix epoch, read from the system clock once. This is the
// one wall-clock read of the timer path and belongs to a composition root at startup, never to a
// test or a frame.
[[nodiscard]] double system_epoch_offset_ms(const runtime::Clock& clock);

} // namespace tessera::appfw
