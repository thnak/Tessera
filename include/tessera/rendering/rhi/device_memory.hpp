// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/heap_budget.hpp"
#include "tessera/rendering/rhi/types.hpp"

#include <array>
#include <cstdint>

namespace tessera::rendering::rhi {

// GPU memory the device's allocator holds (issue #13). `block_bytes` is what was requested from the
// driver; `allocation_bytes` is the part handed to live buffers and images, so the gap is allocator
// slack. `buffer_bytes` and `image_bytes` split the live resources by kind: buffers are exact,
// images are estimated as extent x texel size (x samples, plus the resolve image, for multisampled
// targets), and presentation images are not counted because the driver owns them. All zero on
// backends that do not track it.
//
// `categories` (RHI 1.14, #703) splits the same live bytes by *purpose*; the two views describe
// the one live set, so a backend filling both keeps them consistent (unattributed -> `Other`).
//
// `heaps` (RHI 1.23) carries the driver-reported per-heap usage and budget. Driver budgets are
// advisory corroboration for memory pressure, never a deterministic budget row (issue #1790).
struct DeviceMemoryStats {
    std::uint64_t buffer_bytes = 0;
    std::uint64_t image_bytes = 0;
    std::uint64_t block_bytes = 0;
    std::uint64_t allocation_bytes = 0;
    std::uint32_t block_count = 0;
    std::uint32_t allocation_count = 0;
    // Indexed by `static_cast<std::size_t>(MemoryCategory)`. All zero on backends that do not
    // track categories.
    std::array<MemoryCategoryStats, kMemoryCategoryCount> categories{};
    // Per-heap usage/budget for reporting; zero heaps on backends without it.
    HeapBudgets heaps{};
};

} // namespace tessera::rendering::rhi
