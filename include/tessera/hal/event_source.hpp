// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>

namespace tessera::hal {

// A handle for one registered loop source; 0 is never a valid id.
using SourceId = std::uint32_t;
inline constexpr SourceId kInvalidSourceId = 0;

// An fd or OS handle the loop waits on beside the windows and the wake (ADR-142 section 1). The
// callback is a plain function pointer plus a user pointer, so registering a source never
// allocates and the callback can be stored in a fixed table. It runs on the loop thread when the
// source is readable, never from inside the OS wait, and must not throw.
struct EventSourceDesc {
    int fd = -1;               // POSIX descriptor, or -1
    void* os_handle = nullptr; // Win32 HANDLE, or nullptr
    void (*on_ready)(void* user) noexcept = nullptr;
    void* user = nullptr;
};

// The two values a host loop adds to its own wait to learn that Tessera needs a tick; the same
// pair `hal::WakeSource` exposes (`file_descriptor()`, `os_event()`).
struct WakeHandle {
    int fd = -1;
    void* os_event = nullptr;
};

} // namespace tessera::hal
