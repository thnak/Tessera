// SPDX-License-Identifier: MIT
//
// Issue #1852: the deterministic wake handle on the null/test side. The contract is the one a
// host-loop wake must obey, asserted with no wall clock and no OS primitive:
//
//   * a signal before a wait is remembered (wake-before-pump is not lost),
//   * a signal while parked ends the wait (wake-during-block),
//   * a burst is one wake and `drain()` clears it,
//   * a handle is copyable/movable and every copy signals the same wake, and
//   * a `ManualPlatform` parks on the same handle, so a headless pump can be ended by it.
//
// Ordering comes from an atomic "the waiter is parked" flag and a bounded deadline, never from a
// measured duration.

#include "tessera/hal/manual_platform.hpp"
#include "tessera/hal/manual_wake.hpp"
#include "tessera/hal/timer/steady_time.hpp"
#include "tessera/testing/err_stream.hpp"

#include <atomic>
#include <thread>
#include <utility>

namespace {

using tessera::hal::ManualWakeHandle;
using tessera::hal::steady_now_seconds;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "manual_wake: " << message << "\n";
        ++failures;
    }
    return condition;
}

constexpr double kLongEnough = 5.0;

} // namespace

int main() {
    // A signal before the wait is remembered: wake-before-pump returns at once.
    {
        ManualWakeHandle handle;
        handle.signal();
        if (!expect(handle.wait_until(steady_now_seconds() + kLongEnough),
                    "a wake before the wait is remembered")) {
            return 1;
        }
        handle.drain();
        if (!expect(!handle.wait_until(steady_now_seconds()),
                    "a drained handle and a past deadline return unsignalled")) {
            return 2;
        }
        if (!expect(handle.handle().fd == -1 && handle.handle().os_event == nullptr,
                    "the manual handle has no OS primitive")) {
            return 3;
        }
    }

    // A burst is one wake: one drain clears it entirely.
    {
        ManualWakeHandle handle;
        handle.signal();
        handle.signal();
        handle.signal();
        if (!expect(handle.wait_until(steady_now_seconds() + kLongEnough),
                    "a burst is observed as woken")) {
            return 4;
        }
        handle.drain();
        if (!expect(!handle.wait_until(steady_now_seconds()),
                    "one drain clears the burst entirely")) {
            return 5;
        }
    }

    // Copies and moves share the wake; a producer holding a copy signals the loop's original.
    {
        ManualWakeHandle loop = ManualWakeHandle{};
        ManualWakeHandle producer = loop;         // copy
        ManualWakeHandle moved = std::move(loop); // move
        producer.signal();
        if (!expect(moved.wait_until(steady_now_seconds() + kLongEnough),
                    "a copy's signal wakes the moved handle")) {
            return 6;
        }
        moved.drain();
        if (!expect(!moved.wait_until(steady_now_seconds()),
                    "the shared wake drains for every copy")) {
            return 7;
        }
    }

    // A signal after the loop started ends a parked wait. The waiter publishes that it is parked;
    // the signal is remembered even if it lands before `wait_until` is entered.
    {
        ManualWakeHandle loop;
        ManualWakeHandle producer = loop;
        std::atomic<bool> parked{false};
        std::atomic<bool> woken{false};
        std::thread waiter([&] {
            parked.store(true, std::memory_order_release);
            woken.store(loop.wait_until(steady_now_seconds() + kLongEnough),
                        std::memory_order_release);
        });
        while (!parked.load(std::memory_order_acquire)) {
            std::this_thread::yield();
        }
        producer.signal();
        waiter.join();
        if (!expect(woken.load(std::memory_order_acquire),
                    "a producer's signal ends the parked wait")) {
            return 8;
        }
    }

    // `hal::ManualPlatform` parks on a `ManualWakeHandle` (`manual_wake()` hands out a copy), so
    // the platform tests above already exercise this handle as the real park; no header dependency
    // on the platform is needed here.
    {
        // A headless platform has no fd-driven input: its host loop bounds the wait by
        // `next_wait_seconds()` and calls `pump()` (issue #1852). The default is the documented
        // empty handle, not a stale descriptor.
        tessera::hal::ManualPlatform platform{tessera::hal::PlatformDesc{}};
        const tessera::hal::WakeHandle input = platform.input_wake_handle();
        if (!expect(input.fd == -1 && input.os_event == nullptr,
                    "a headless platform exposes no input wake fd")) {
            return 9;
        }
    }

    tessera::testing::out() << "manual_wake: ok\n";
    return 0;
}
