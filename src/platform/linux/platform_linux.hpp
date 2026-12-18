// SPDX-License-Identifier: MIT
//
// Private selection edge of the Linux process platform (ADR-142 landing 2/3). Each backend lives
// in its own translation unit so no platform file carries both the X11 and Wayland code.

#pragma once

#include "tessera/hal/platform_desc.hpp"

#include <memory>

namespace tessera::hal {

class Platform;

#if defined(TESSERA_HAS_X11)
[[nodiscard]] std::unique_ptr<Platform> make_x11_platform(const PlatformDesc& desc);
#endif
#if defined(TESSERA_HAS_WAYLAND)
[[nodiscard]] std::unique_ptr<Platform> make_wayland_platform(const PlatformDesc& desc,
                                                              bool* connected = nullptr);
#endif

} // namespace tessera::hal
