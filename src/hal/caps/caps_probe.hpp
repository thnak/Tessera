// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/platform/platform_caps.hpp"

#include <cstdint>

// The probes the registry is built from. Each has exactly one definition per build, chosen by
// CMake (src/hal/caps/CMakeLists.txt): the CPU probe by architecture family, the system probes by
// operating system (src/platform/*).
namespace tessera::platform::detail {

// The tiers the CPU and the OS can run, ignoring build options.
[[nodiscard]] IsaSet probe_hardware_isas() noexcept;

// Installed physical memory in bytes, 0 when the platform cannot say.
[[nodiscard]] std::uint64_t probe_total_memory_bytes() noexcept;

// True when environment variable `name` is set to anything but empty or "0".
[[nodiscard]] bool env_flag_enabled(const char* name) noexcept;

} // namespace tessera::platform::detail
