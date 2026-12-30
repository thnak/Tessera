// SPDX-License-Identifier: MIT
//
// Shared by the X11 window tests. Each one drives a Tessera window from a second X connection, and
// every test under one ctest run may share a server, so two rules hold:
//
//   * Name a window through the HAL's native handle, never by walking the root tree: another
//     client's window can vanish mid-walk, and Xlib's default error handler then ends the test.
//   * The server promises no order between two connections. A round trip on the sender and then one
//     on the receiver is the barrier: what the first sent is in the second's event queue after it.
//     A sleep or a timed pump is not.

#pragma once

#include "tessera/hal/platform.hpp"
#include "tessera/hal/window.hpp"

#include <X11/Xlib.h>
// X.h defines `CursorShape` as an object-like macro, which would rewrite the HAL enumerator names.
#ifdef CursorShape
#undef CursorShape
#endif

#include <cstdint>

namespace tessera::test {

inline ::Window native_window(const hal::Window& window) {
    return static_cast<::Window>(reinterpret_cast<std::uintptr_t>(window.native_handle().window));
}

inline Display* window_display(const hal::Window& window) {
    return static_cast<Display*>(window.native_handle().display);
}

// What `peer` sent is now queued on the window's connection.
inline void sync_to_window(Display* peer, const hal::Window& window) {
    XSync(peer, False);
    XSync(window_display(window), False);
}

// What the window's connection sent is now queued on `peer`.
inline void sync_from_window(const hal::Window& window, Display* peer) {
    XSync(window_display(window), False);
    XSync(peer, False);
}

// Delivers everything `peer` sent: after this the window and its input queue have seen it.
inline void deliver(Display* peer, const hal::Window& window, hal::Platform& platform) {
    sync_to_window(peer, window);
    (void)platform.pump(0.0);
}

} // namespace tessera::test
