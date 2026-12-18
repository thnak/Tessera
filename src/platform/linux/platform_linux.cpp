// SPDX-License-Identifier: MIT

// Linux platform selection (ADR-142 landing 2). One instance owns one X11 Display or one Wayland
// wl_display; the selection order is the one window_linux.cpp documented before the loop moved
// process-level: TESSERA_WINDOW_BACKEND pins, WAYLAND_DISPLAY selects Wayland with an X11 fallback,
// otherwise X11. The backend classes live in platform_x11.cpp and platform_wayland.cpp.

#include "platform_common.hpp"
#include "platform_linux.hpp"
#include "tessera/hal/platform.hpp"

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string_view>

namespace tessera::hal {

std::unique_ptr<Platform> make_stub_platform(const PlatformDesc& desc);

namespace {

#if defined(TESSERA_HAS_WAYLAND)
bool env_set(const char* name) {
    const char* value = std::getenv(name);
    return value != nullptr && value[0] != '\0';
}
#endif

enum class ForcedBackend : std::uint8_t { Auto, X11, Wayland };

ForcedBackend forced_backend() {
    const char* value = std::getenv("TESSERA_WINDOW_BACKEND");
    if (value == nullptr) {
        return ForcedBackend::Auto;
    }
    if (std::string_view(value) == "x11") {
        return ForcedBackend::X11;
    }
    if (std::string_view(value) == "wayland") {
        return ForcedBackend::Wayland;
    }
    return ForcedBackend::Auto;
}

} // namespace

std::unique_ptr<Platform> make_linux_platform(const PlatformDesc& desc) {
    switch (forced_backend()) {
    case ForcedBackend::Wayland:
#if defined(TESSERA_HAS_WAYLAND)
        return make_wayland_platform(desc);
#else
        return make_stub_platform(desc);
#endif
    case ForcedBackend::X11:
#if defined(TESSERA_HAS_X11)
        return make_x11_platform(desc);
#else
        return make_stub_platform(desc);
#endif
    case ForcedBackend::Auto:
        break;
    }
#if defined(TESSERA_HAS_WAYLAND)
    if (env_set("WAYLAND_DISPLAY")) {
        bool connected = false;
        auto wayland = make_wayland_platform(desc, &connected);
        if (connected) {
            return wayland;
        }
        std::fprintf(stderr, "TESSERA_WINDOW_WAYLAND_UNSUPPORTED: cannot connect to the Wayland "
                             "compositor (WAYLAND_DISPLAY)\n");
    }
#endif
#if defined(TESSERA_HAS_X11)
    return make_x11_platform(desc);
#else
    return make_stub_platform(desc);
#endif
}

} // namespace tessera::hal
