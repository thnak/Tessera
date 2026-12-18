// SPDX-License-Identifier: MIT

// Headless factory overload: `ManualPlatform` owns its own clock so a caller that only has a
// `PlatformDesc` gets a self-contained deterministic platform.

#include "tessera/hal/manual_platform.hpp"
#include "tessera/hal/platform_desc.hpp"
#include "tessera/runtime/clock.hpp"

#include <memory>

namespace tessera::hal {

// Declared in manual_platform.hpp? Keep the factory here beside the headless construction so the
// platform library has one owner of the headless path.
std::unique_ptr<Platform> make_headless_platform(const PlatformDesc& desc) {
    return std::make_unique<ManualPlatform>(desc);
}

} // namespace tessera::hal
