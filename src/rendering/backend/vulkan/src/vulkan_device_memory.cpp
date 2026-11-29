// SPDX-License-Identifier: MIT
//
// The Vulkan device's allocator and its memory reporting: allocator creation, the byte accounting
// behind rhi::DeviceMemoryStats and the per-heap budgets (RHI 1.23).

#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "vulkan_internal.hpp"

#include <algorithm>
#include <array>

namespace tessera::rendering::vulkan {

void VulkanDevice::create_allocator() {
    VmaVulkanFunctions functions{};
    VmaAllocatorCreateInfo create_info{};
    create_info.instance = instance_;
    create_info.physicalDevice = physical_device_;
    create_info.device = device_;
    create_info.vulkanApiVersion = VK_API_VERSION_1_3;
    // With VK_EXT_memory_budget enabled VMA reads the driver's per-heap usage and budget instead of
    // estimating them (RHI 1.23 heap budgets); the flag is invalid without the extension.
    if (memory_budget_enabled_) {
        create_info.flags |= VMA_ALLOCATOR_CREATE_EXT_MEMORY_BUDGET_BIT;
    }
    // The default (a fraction of a heap, 32 MiB on the first block of a large heap) is sized for
    // games. A host-visible block is pinned system memory on most drivers, so a window with a few
    // MiB of live resources held ~68 MiB of it (measured on a two-button demo). 16 MiB keeps the
    // first blocks at 2 MiB and larger resources get dedicated or doubled blocks.
    create_info.preferredLargeHeapBlockSize = 16ULL * 1024ULL * 1024ULL;
    check_vk(vmaImportVulkanFunctionsFromVolk(&create_info, &functions),
             "vmaImportVulkanFunctionsFromVolk");
    create_info.pVulkanFunctions = &functions;
    check_vk(vmaCreateAllocator(&create_info, &allocator_), "vmaCreateAllocator");
}

rhi::HeapBudgets VulkanDevice::heap_budgets() const {
    rhi::HeapBudgets budgets;
    if (allocator_ == nullptr) {
        return budgets;
    }
    const VkPhysicalDeviceMemoryProperties* properties = nullptr;
    vmaGetMemoryProperties(allocator_, &properties);
    std::array<VmaBudget, VK_MAX_MEMORY_HEAPS> raw{};
    vmaGetHeapBudgets(allocator_, raw.data());
    const std::uint32_t count = std::min<std::uint32_t>(
        properties->memoryHeapCount, static_cast<std::uint32_t>(rhi::kMaxHeapBudgets));
    budgets.count = count;
    budgets.driver_reported = memory_budget_enabled_;
    for (std::uint32_t i = 0; i < count; ++i) {
        budgets.heaps[i].usage_bytes = raw[i].usage;
        budgets.heaps[i].budget_bytes = raw[i].budget;
        budgets.heaps[i].device_local =
            (properties->memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) != 0;
    }
    return budgets;
}

rhi::DeviceMemoryStats VulkanDevice::memory_statistics() const {
    rhi::DeviceMemoryStats stats;
    if (allocator_ == nullptr) {
        return stats;
    }
    VmaTotalStatistics total{};
    vmaCalculateStatistics(allocator_, &total);
    stats.buffer_bytes = static_cast<std::uint64_t>(buffer_bytes_);
    stats.image_bytes = static_cast<std::uint64_t>(image_bytes_);
    stats.block_bytes = total.total.statistics.blockBytes;
    stats.allocation_bytes = total.total.statistics.allocationBytes;
    stats.block_count = total.total.statistics.blockCount;
    stats.allocation_count = total.total.statistics.allocationCount;
    // Per-category live bytes and peak (RHI 1.14, issue #703). These are the device's own tally,
    // not a second one derived from VMA: VMA knows a block's size, not what the block is for.
    for (std::size_t i = 0; i < rhi::kMemoryCategoryCount; ++i) {
        stats.categories[i].live_bytes = static_cast<std::uint64_t>(category_bytes_[i]);
        stats.categories[i].peak_bytes = category_peak_bytes_[i];
    }
    stats.heaps = heap_budgets();
    return stats;
}

} // namespace tessera::rendering::vulkan
