// SPDX-License-Identifier: MIT

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace tessera::rendering::rhi {

// Upper bound on memory heaps a device reports; Vulkan's own limit (VK_MAX_MEMORY_HEAPS) is 16, and
// real devices expose two or three.
inline constexpr std::size_t kMaxHeapBudgets = 16;

// One memory heap as the driver sees it (RHI 1.23). `usage_bytes` is what this process holds in the
// heap and `budget_bytes` is what the OS says it may hold before it is demoted or evicted. Both are
// driver- and machine-dependent, so they are for reporting (VRAM in a benchmark, a low-memory
// warning) and never a deterministic budget row.
struct HeapBudget {
    std::uint64_t usage_bytes = 0;
    std::uint64_t budget_bytes = 0;
    bool device_local = false;
};

// Per-heap usage and budget. `count` is zero on a backend that does not report heaps (null).
// `driver_reported` is true when the numbers come from the driver (VK_EXT_memory_budget enabled)
// and false when the allocator estimated them from its own blocks and the heap size, which is a
// fallback good for relative growth but not for "how much VRAM is left".
struct HeapBudgets {
    std::uint32_t count = 0;
    bool driver_reported = false;
    std::array<HeapBudget, kMaxHeapBudgets> heaps{};
};

} // namespace tessera::rendering::rhi
