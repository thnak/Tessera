// SPDX-License-Identifier: MIT

// Memory accounting and DXGI budget reporting of D3d12Device (split from d3d12_device.cpp for the
// source-size gate).

#include "d3d12_internal.hpp"

namespace tessera::rendering::d3d12 {

void D3d12Device::account(rhi::MemoryCategory category, std::int64_t delta) {
    CategoryCounter& counter = categories_[static_cast<std::size_t>(category)];
    if (delta >= 0) {
        const std::uint64_t live = counter.live.fetch_add(static_cast<std::uint64_t>(delta)) +
                                   static_cast<std::uint64_t>(delta);
        std::uint64_t peak = counter.peak.load();
        while (live > peak && !counter.peak.compare_exchange_weak(peak, live)) {
        }
    } else {
        counter.live.fetch_sub(static_cast<std::uint64_t>(-delta));
    }
}

rhi::DeviceMemoryStats D3d12Device::memory_statistics() const {
    rhi::DeviceMemoryStats stats;
    for (std::size_t index = 0; index < rhi::kMemoryCategoryCount; ++index) {
        stats.categories[index].live_bytes = categories_[index].live.load();
        stats.categories[index].peak_bytes = categories_[index].peak.load();
        const auto category = static_cast<rhi::MemoryCategory>(index);
        const bool buffer = category <= rhi::MemoryCategory::Storage;
        (buffer ? stats.buffer_bytes : stats.image_bytes) += stats.categories[index].live_bytes;
    }
    stats.allocation_bytes = stats.buffer_bytes + stats.image_bytes;
    ComPtr<IDXGIAdapter3> adapter3;
    if (adapter_ != nullptr && SUCCEEDED(adapter_.As(&adapter3))) {
        const DXGI_MEMORY_SEGMENT_GROUP groups[] = {DXGI_MEMORY_SEGMENT_GROUP_LOCAL,
                                                    DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL};
        for (const DXGI_MEMORY_SEGMENT_GROUP group : groups) {
            DXGI_QUERY_VIDEO_MEMORY_INFO info{};
            if (SUCCEEDED(adapter3->QueryVideoMemoryInfo(0, group, &info))) {
                rhi::HeapBudget& heap = stats.heaps.heaps[stats.heaps.count++];
                heap.usage_bytes = info.CurrentUsage;
                heap.budget_bytes = info.Budget;
                heap.device_local = group == DXGI_MEMORY_SEGMENT_GROUP_LOCAL;
            }
        }
        stats.heaps.driver_reported = stats.heaps.count > 0;
    }
    return stats;
}

} // namespace tessera::rendering::d3d12
