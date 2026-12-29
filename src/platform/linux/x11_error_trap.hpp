// SPDX-License-Identifier: MIT

#pragma once

#include <X11/Xlib.h>

namespace tessera::hal::detail {

// Xlib's default error handler terminates the process. A request that may legitimately be refused
// (an optional XI2 mask, anything sent to another client's window, which can vanish at any time) is
// issued under this trap, which records the protocol error instead. Traps do not nest: the last
// recorded code is process-wide, and every X call here runs on the UI thread.
class X11ErrorTrap {
public:
    explicit X11ErrorTrap(Display* display)
        : display_(display),
          previous_(XSetErrorHandler(record)) {
        code() = 0;
    }
    ~X11ErrorTrap() {
        XSync(display_, False); // errors arrive asynchronously: take them before letting go
        XSetErrorHandler(previous_);
    }

    X11ErrorTrap(const X11ErrorTrap&) = delete;
    X11ErrorTrap& operator=(const X11ErrorTrap&) = delete;

    // Forces the round trip before the answer is read.
    [[nodiscard]] bool failed() {
        XSync(display_, False);
        return code() != 0;
    }

private:
    static int& code() {
        static int last = 0;
        return last;
    }
    static int record(Display* /*display*/, XErrorEvent* event) {
        code() = event != nullptr ? event->error_code : 0;
        return 0;
    }

    Display* display_ = nullptr;
    int (*previous_)(Display*, XErrorEvent*) = nullptr;
};

} // namespace tessera::hal::detail
