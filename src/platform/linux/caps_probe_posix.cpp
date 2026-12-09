// SPDX-License-Identifier: MIT
//
// The system probes for every POSIX target (Linux, Android, macOS, iOS, Emscripten); the Windows
// ones are src/platform/windows/caps_probe_win32.cpp.

#include "caps_probe.hpp"

#include <cstdlib>
#include <cstring>
#include <unistd.h>

namespace tessera::platform::detail {

std::uint64_t probe_total_memory_bytes() noexcept {
#if defined(_SC_PHYS_PAGES) && defined(_SC_PAGESIZE)
    const long pages = sysconf(_SC_PHYS_PAGES);
    const long page_size = sysconf(_SC_PAGESIZE);
    if (pages > 0 && page_size > 0) {
        return static_cast<std::uint64_t>(pages) * static_cast<std::uint64_t>(page_size);
    }
#endif
    return 0;
}

bool env_flag_enabled(const char* name) noexcept {
    const char* value = std::getenv(name);
    return value != nullptr && value[0] != '\0' && std::strcmp(value, "0") != 0;
}

} // namespace tessera::platform::detail
