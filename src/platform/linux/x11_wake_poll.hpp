// SPDX-License-Identifier: MIT
//
// The X11 idle poll with the completion wake joined beside the display fd (issue #842).
//
// Split out of `window.cpp`, which is at its size budget: the wait loop there only needs the
// decision "display ready / wake signalled / timed out / error", not the descriptor bookkeeping.
//
// The display fd stays first so the existing display-error handling is unchanged when no wake is
// installed. The wake fd is only added when one exists, so a host that never installs a wake gets
// the display-only poll it had before, byte for byte.

#pragma once

#include <cerrno>
#include <climits>
#include <cmath>
#include <functional>
#include <poll.h>

namespace tessera::hal::detail {

enum class X11PollResult : unsigned char {
    // The display is readable: drain and re-check for normalized events.
    Display,
    // The completion wake fired: a completion is queued, and the caller returns so the runtime
    // loop drains it on this thread.
    Wake,
    Timeout,
    // POLLERR/POLLHUP/POLLNVAL on the display, or poll() itself failed.
    Error,
};

// Polls `display_fd` and, when `wake_fd` is non-negative, the wake beside it. `milliseconds` is
// already clamped and rounded up by the caller, except for -1 (the settled park): `poll(-1)`
// blocks until a descriptor is readable, so the park contributes zero wakes. Callers treat a
// Timeout from a -1 poll (which cannot happen) as a spurious wake and re-park.
inline X11PollResult x11_poll_for_events(int display_fd, int wake_fd, int milliseconds) {
    pollfd descriptors[2] = {};
    const nfds_t count = wake_fd >= 0 ? 2 : 1;
    descriptors[0].fd = display_fd;
    descriptors[0].events = POLLIN;
    if (wake_fd >= 0) {
        descriptors[1].fd = wake_fd;
        descriptors[1].events = POLLIN;
    }
    const int result = ::poll(descriptors, count, milliseconds);
    if (result > 0) {
        if (wake_fd >= 0 && (descriptors[1].revents & POLLIN) != 0) {
            return X11PollResult::Wake;
        }
        if ((descriptors[0].revents & (POLLERR | POLLHUP | POLLNVAL)) != 0) {
            return X11PollResult::Error;
        }
        return X11PollResult::Display;
    }
    return result == 0 ? X11PollResult::Timeout : X11PollResult::Error;
}

// The two halves of an X11 event wait, as free functions so window.cpp - which is over its size
// budget - keeps only the owner-thread guard and the dispatch. The callables are the owning
// window's own operations (pump, pending check, display-fd read, poll, wake drain), so no class
// internals cross the TU boundary. `x11_wait_infinite` is the settled park: poll(-1) blocks
// until the display or the completion wake is readable, contributing zero wakes.
// `x11_wait_bounded` is the pre-existing budgeted loop, moved verbatim except for the callable
// seam. Both return exactly what the in-class loop returned.
inline bool x11_wait_infinite(const std::function<void()>& pump,
                              const std::function<bool()>& has_pending_events,
                              const std::function<int()>& display_fd,
                              const std::function<int()>& wake_fd,
                              const std::function<void()>& drain_wake) {
    for (;;) {
        pump();
        if (has_pending_events()) {
            return true;
        }
        switch (x11_poll_for_events(display_fd(), wake_fd(), -1)) {
        case X11PollResult::Wake:
            drain_wake();
            pump();
            return true; // A completion is queued: the loop drains it on this thread.
        case X11PollResult::Display:
            continue; // Readable: drain and re-check for normalized events.
        case X11PollResult::Timeout:
            continue; // poll(-1) never times out; re-park on a spurious wake.
        case X11PollResult::Error:
            break;
        }
        if (errno == EINTR) {
            continue; // A signal interrupted the unbounded park: re-park, not spin.
        }
        return has_pending_events();
    }
}

inline bool
x11_wait_bounded(double deadline_seconds, double (*now_seconds)(),
                 double (*seconds_until)(double, double), const std::function<void()>& pump,
                 const std::function<bool()>& has_pending_events,
                 const std::function<int()>& display_fd, const std::function<int()>& wake_fd,
                 const std::function<void()>& drain_wake, void (*wait_until_seconds)(double)) {
    for (;;) {
        pump();
        if (has_pending_events()) {
            return true;
        }
        const double remaining = seconds_until(now_seconds(), deadline_seconds);
        if (remaining <= 0.0) {
            return false;
        }
        // poll() takes whole milliseconds. Round up (and never pass 0) so a sub-millisecond
        // remainder parks once instead of spinning, and clamp so the wait stays bounded.
        const double wait_milliseconds = std::max(1.0, std::ceil(remaining * 1000.0));
        const int milliseconds = wait_milliseconds >= static_cast<double>(INT_MAX)
                                     ? INT_MAX
                                     : static_cast<int>(wait_milliseconds);
        switch (x11_poll_for_events(display_fd(), wake_fd(), milliseconds)) {
        case X11PollResult::Wake:
            drain_wake();
            pump();
            return true;
        case X11PollResult::Display:
            continue;
        case X11PollResult::Timeout:
            pump();
            return has_pending_events();
        case X11PollResult::Error:
            break;
        }
        if (errno == EINTR) {
            continue;
        }
        wait_until_seconds(deadline_seconds);
        pump();
        return has_pending_events();
    }
}

} // namespace tessera::hal::detail
