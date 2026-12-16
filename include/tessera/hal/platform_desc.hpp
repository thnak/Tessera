// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>

namespace tessera::hal {

// Who owns the OS event loop (ADR-142 section 1).
enum class LoopMode : std::uint8_t {
    Owned,      // Tessera owns the OS loop: `Platform::run()` blocks until `stop()`.
    HostPumped, // The host owns it and calls `Platform::pump()`; Tessera never blocks past the
                // timeout.
};

struct PlatformDesc {
    LoopMode mode = LoopMode::Owned;
    // Headless/test: no OS connection, a deterministic clock and injectable events
    // (`hal::ManualPlatform`).
    bool headless = false;
};

} // namespace tessera::hal
