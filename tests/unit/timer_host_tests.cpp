// SPDX-License-Identifier: MIT

// `TimerHost` (ADR-104, issue #1526): timers on the injected clock and the loop's timer queue,
// restart on re-arm, idempotent disarm, the interval clamp, and the queue's own pause. A
// `ManualClock` makes every deadline exact; nothing reads a wall clock.

#include "tessera/appfw/timer_host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/timer_queue.hpp"
#include "tessera/testing/err_stream.hpp"

#include <limits>
#include <string_view>

namespace {

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

using tessera::appfw::TimerHost;
using tessera::appfw::TimerSlot;
using tessera::runtime::ManualClock;
using tessera::runtime::TimerQueue;

struct Rig {
    ManualClock clock{10.0};
    TimerQueue queue{4};
    TimerHost host{clock, queue};

    // Moves the clock forward and fires what is due, as the loop's tick does.
    std::size_t advance(double seconds) {
        clock.advance(seconds);
        return queue.fire_due(clock.now_seconds());
    }
};

void test_timeout_fires_once_at_its_deadline() {
    Rig rig;
    TimerSlot slot;
    int fired = 0;
    check(rig.host.arm_timeout(slot, 500.0, [&] { ++fired; }), "the timeout arms");
    check(slot.armed, "the slot records it");
    check(rig.queue.next_deadline_seconds() == 10.5, "the deadline is now plus the delay");
    rig.advance(0.499);
    check(fired == 0, "nothing fires before the deadline");
    rig.advance(0.001);
    check(fired == 1, "it fires at the deadline");
    rig.advance(5.0);
    check(fired == 1, "and only once");
    check(rig.queue.size() == 0, "the queue holds nothing, so an idle app parks");
}

void test_negative_delay_is_due_now() {
    Rig rig;
    TimerSlot slot;
    int fired = 0;
    check(rig.host.arm_timeout(slot, -40.0, [&] { ++fired; }), "a negative delay arms");
    rig.advance(0.0);
    check(fired == 1, "it is due at once");
}

void test_rearm_restarts() {
    Rig rig;
    TimerSlot slot;
    int first = 0;
    int second = 0;
    check(rig.host.arm_timeout(slot, 1000.0, [&] { ++first; }), "arms");
    rig.advance(0.6);
    check(rig.host.arm_timeout(slot, 1000.0, [&] { ++second; }), "re-arms the same slot");
    check(rig.queue.size() == 1, "the first run's timer is gone");
    rig.advance(0.6);
    check(first == 0 && second == 0, "the restart measured from the re-arm");
    rig.advance(0.4);
    check(first == 0 && second == 1, "only the new callback fires");
}

void test_disarm() {
    Rig rig;
    TimerSlot slot;
    int fired = 0;
    check(rig.host.arm_timeout(slot, 100.0, [&] { ++fired; }), "arms");
    rig.host.disarm(slot);
    check(!slot.armed && rig.queue.size() == 0, "disarm cancels it");
    rig.host.disarm(slot);
    rig.advance(1.0);
    check(fired == 0, "a disarmed timer never fires");

    TimerSlot never;
    rig.host.disarm(never);
    check(!never.armed, "a slot that never armed is a no-op");

    check(rig.host.arm_timeout(slot, 100.0, [&] { ++fired; }), "arms again");
    rig.advance(0.2);
    check(fired == 1, "fires");
    rig.host.disarm(slot);
    check(rig.queue.size() == 0, "disarming a fired one-shot is harmless");
}

void test_interval_cadence_and_clamp() {
    Rig rig;
    TimerSlot slot;
    int fired = 0;
    check(rig.host.arm_interval(slot, 1000.0, [&] { ++fired; }), "the interval arms");
    rig.advance(1.0);
    check(fired == 1, "first fire one period after arming");
    rig.advance(1.0);
    rig.advance(1.0);
    check(fired == 3, "then once per period");
    rig.advance(10.0);
    check(fired == 4, "a long gap fires once, not a burst");
    rig.host.disarm(slot);
    rig.advance(5.0);
    check(fired == 4, "a disarmed interval stops");

    TimerSlot fast;
    int fast_fired = 0;
    check(rig.host.arm_interval(fast, 1.0, [&] { ++fast_fired; }), "a 1 ms interval arms");
    rig.advance(0.049);
    check(fast_fired == 0, "but is clamped up to the minimum period");
    rig.advance(0.001);
    check(fast_fired == 1, "which is tessera::appfw::kMinTimerIntervalMs");
}

void test_refusals() {
    Rig rig;
    TimerSlot slot;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    check(!rig.host.arm_timeout(slot, nan, [] {}), "a NaN delay is refused");
    check(!rig.host.arm_interval(slot, std::numeric_limits<double>::infinity(), [] {}),
          "an infinite period is refused");
    check(!rig.host.arm_timeout(slot, 10.0, nullptr), "an empty callback is refused");
    check(!slot.armed && rig.queue.size() == 0, "a refusal leaves nothing armed");

    TimerSlot slots[5];
    int armed = 0;
    for (TimerSlot& each : slots) {
        armed += rig.host.arm_timeout(each, 10.0, [] {}) ? 1 : 0;
    }
    check(armed == 4, "a full queue refuses the next timer");
    check(!slots[4].armed, "and the slot says so");
}

void test_paused_queue_holds_timers() {
    Rig rig;
    TimerSlot slot;
    int fired = 0;
    check(rig.host.arm_timeout(slot, 100.0, [&] { ++fired; }), "arms");
    rig.queue.set_paused(true);
    rig.advance(1.0);
    check(fired == 0, "a suspended app fires nothing");
    check(rig.queue.next_deadline_seconds() == tessera::runtime::kNoDeadline,
          "and does not ask the loop to wake");
    rig.queue.set_paused(false);
    rig.advance(0.0);
    check(fired == 1, "the overdue timer fires on resume");
}

} // namespace

// Surface pause and the `keep_alive` opt-out (ADR-104 follow-up 4, issue #1526): a per-surface
// host pauses only its own timers, leaves a sibling/group timer alone, and a keep-alive timer keeps
// firing while its surface is hidden. A paused timer wakes nothing until resume, then fires once.
void test_surface_pause_and_keep_alive() {
    Rig rig;
    TimerHost group{rig.clock, rig.queue};
    TimerHost surface{group};
    TimerSlot paused;
    TimerSlot keep;
    TimerSlot other;
    int paused_fired = 0;
    int keep_fired = 0;
    int other_fired = 0;
    check(surface.arm_timeout(paused, 100.0, [&] { ++paused_fired; }), "the surface timer arms");
    check(
        surface.arm_timeout(keep, 200.0, [&] { ++keep_fired; }, true), "the keep-alive timer arms");
    check(group.arm_timeout(other, 100.0, [&] { ++other_fired; }), "the group timer arms");

    surface.set_paused(true);
    check(surface.paused(), "the surface host reports paused");
    // The group timer's 10.1 s deadline is the next wake; the paused surface timer's equal deadline
    // is skipped, and the keep-alive one is at 10.2 s.
    check(rig.queue.next_deadline_seconds() == 10.1, "the paused timer is not the next wake");
    rig.advance(0.1);
    check(paused_fired == 0, "a paused surface timer does not fire");
    check(other_fired == 1, "a timer on another host is unaffected by the surface pause");
    rig.advance(0.1);
    check(keep_fired == 1, "a keep-alive timer fires while its surface is hidden");
    check(paused_fired == 0, "the paused timer still waits");
    check(rig.queue.next_deadline_seconds() == tessera::runtime::kNoDeadline,
          "with only the paused one left nothing asks the loop to wake");

    surface.set_paused(false);
    rig.advance(0.0);
    check(paused_fired == 1, "the overdue timer fires once on resume");

    // A host destroyed with an armed timer drops it from the shared queue instead of leaving a
    // callback behind.
    {
        TimerHost ephemeral{group};
        TimerSlot slot;
        check(ephemeral.arm_timeout(slot, 300.0, [] {}), "an ephemeral host arms a timer");
    }
    check(rig.queue.size() == 0, "destroying a host cancels its gate's timers");
}

// Issue #1611: `now_ms` is the clock in whole milliseconds plus the anchor a root sets, so
// `useNow` is exact under a ManualClock and an anchored clock reads Unix milliseconds.
void test_now_reads_the_injected_clock() {
    Rig rig;
    check(rig.host.now_ms() == 10000.0, "unanchored, it is the clock's own scale in ms");
    rig.clock.advance(0.0019);
    check(rig.host.now_ms() == 10001.0, "fractions of a millisecond are floored");
    rig.host.set_epoch_offset_ms(1'765'000'000'000.0);
    check(rig.host.now_ms() == 1'765'000'010'001.0, "the anchor is added");
    rig.host.set_epoch_offset_ms(std::numeric_limits<double>::infinity());
    check(rig.host.epoch_offset_ms() == 1'765'000'000'000.0, "a non-finite anchor is ignored");
}

int main() {
    test_timeout_fires_once_at_its_deadline();
    test_negative_delay_is_due_now();
    test_rearm_restarts();
    test_disarm();
    test_interval_cadence_and_clamp();
    test_refusals();
    test_paused_queue_holds_timers();
    test_surface_pause_and_keep_alive();
    test_now_reads_the_injected_clock();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "timer host tests passed\n";
    return 0;
}
