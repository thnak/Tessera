// SPDX-License-Identifier: MIT

// OS platform factory. The backend classes live beside the OS window code; this file only selects
// the one for the build and the runtime environment.

#include "tessera/hal/manual_platform.hpp"
#include "tessera/hal/platform.hpp"

#include <memory>

namespace tessera::hal {

std::unique_ptr<Platform> make_headless_platform(const PlatformDesc& desc);
std::unique_ptr<Platform> make_stub_platform(const PlatformDesc& desc);

#if defined(TESSERA_HAS_X11) || defined(TESSERA_HAS_WAYLAND)
std::unique_ptr<Platform> make_linux_platform(const PlatformDesc& desc);
#endif
#if defined(_WIN32)
std::unique_ptr<Platform> make_win32_platform(const PlatformDesc& desc);
#endif
#if defined(__ANDROID__)
std::unique_ptr<Platform> make_android_platform(const PlatformDesc& desc);
#endif
#if defined(__EMSCRIPTEN__)
std::unique_ptr<Platform> make_web_platform(const PlatformDesc& desc);
#endif

std::unique_ptr<Platform> create_platform(const PlatformDesc& desc) {
    if (desc.headless) {
        return make_headless_platform(desc);
    }
#if defined(__EMSCRIPTEN__)
    return make_web_platform(desc);
#elif defined(__ANDROID__)
    return make_android_platform(desc);
#elif defined(_WIN32)
    return make_win32_platform(desc);
#elif defined(TESSERA_HAS_X11) || defined(TESSERA_HAS_WAYLAND)
    return make_linux_platform(desc);
#else
    return make_stub_platform(desc);
#endif
}

} // namespace tessera::hal
