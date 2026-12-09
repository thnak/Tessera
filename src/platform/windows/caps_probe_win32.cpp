// SPDX-License-Identifier: MIT

#include "caps_probe.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace tessera::platform::detail {

std::uint64_t probe_total_memory_bytes() noexcept {
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    return GlobalMemoryStatusEx(&status) != 0 ? status.ullTotalPhys : 0;
}

bool env_flag_enabled(const char* name) noexcept {
    char value[8] = {};
    const DWORD length = GetEnvironmentVariableA(name, value, sizeof(value));
    // A longer value does not fit the buffer and is certainly not "0".
    return length != 0 && !(length == 1 && value[0] == '0');
}

} // namespace tessera::platform::detail
