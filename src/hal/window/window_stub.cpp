// SPDX-License-Identifier: MIT

#include "tessera/hal/window.hpp"

namespace tessera::hal {

// Platforms without a native window backend keep the seam linkable; windows are created through
// `Platform::create_window` (ADR-142), which returns nullptr there.

} // namespace tessera::hal
