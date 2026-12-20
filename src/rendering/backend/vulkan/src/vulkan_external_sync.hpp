// SPDX-License-Identifier: MIT
//
// RHI 1.35 (issue #1302): the bounded queue of external-fence edges a Vulkan device carries into
// its next submission. `ExternalTexture::acquire` queues a wait on the producer's timeline value
// and `release` queues the renderer's signal; the submitting command list consumes and clears them.
// Kept out of vulkan_device_internal.hpp so that header stays within its size budget.

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>
#include <volk.h>

namespace tessera::rendering::vulkan {

struct VulkanExternalSyncEdge {
    VkSemaphore semaphore = VK_NULL_HANDLE;
    std::uint64_t value = 0;
};

class VulkanExternalSyncQueue {
public:
    // One submission has a fixed semaphore array; exceeding the bound throws rather than silently
    // dropping an edge (a dropped wait would sample a frame the producer is still writing).
    static constexpr std::size_t kMaxEdges = 8;

    void queue_wait(VkSemaphore semaphore, std::uint64_t value) {
        if (waits_.size() >= kMaxEdges) {
            throw std::runtime_error("external texture acquire: more than 8 waits in one frame");
        }
        waits_.push_back({semaphore, value});
    }
    void queue_signal(VkSemaphore semaphore, std::uint64_t value) {
        if (signals_.size() >= kMaxEdges) {
            throw std::runtime_error("external texture release: more than 8 signals in one frame");
        }
        signals_.push_back({semaphore, value});
    }
    [[nodiscard]] std::span<const VulkanExternalSyncEdge> waits() const {
        return waits_;
    }
    [[nodiscard]] std::span<const VulkanExternalSyncEdge> signals() const {
        return signals_;
    }
    void clear() {
        waits_.clear();
        signals_.clear();
    }

private:
    std::vector<VulkanExternalSyncEdge> waits_;
    std::vector<VulkanExternalSyncEdge> signals_;
};

} // namespace tessera::rendering::vulkan
