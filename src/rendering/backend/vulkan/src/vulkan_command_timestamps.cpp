// SPDX-License-Identifier: MIT
//
// Vulkan GPU timestamp recording (docs/design/performance.md section 6.1; ADR-146 landing 6,
// issue #1854). Split out of vulkan_command_list.cpp: the frame pair and the per-pass ring share
// the device's one query pool and the same never-wait read. A reset is recorded only at the first
// recording opportunity because it cannot be recorded inside a render pass.

#include "vulkan_internal.hpp"

#include <cstdint>

namespace tessera::rendering::vulkan {
namespace {

VkCommandBufferBeginInfo one_time_begin_info() {
    VkCommandBufferBeginInfo info{};
    info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    return info;
}

} // namespace

bool VulkanCommandList::begin_gpu_timestamps(std::uint32_t slot) {
    // Must be armed before the first command: the begin timestamp has to precede the frame's work
    // to measure it, and a query reset cannot be recorded inside a render pass.
    if (!usable() || recording_ || submitted_) {
        return false;
    }
    if (owner_.timestamp_query_pool() == VK_NULL_HANDLE ||
        !owner_.timestamp_capability().usable()) {
        return false;
    }
    timestamp_pair_ = slot % VulkanDevice::kGpuTimestampSlots;
    timestamp_begin_pending_ = true;
    return true;
}

bool VulkanCommandList::begin_gpu_pass_timestamps(std::uint32_t slot, std::uint32_t pass_count) {
    if (!usable() || recording_ || submitted_ || pass_count == 0 ||
        pass_count > VulkanDevice::kGpuTimestampPasses) {
        return false;
    }
    if (owner_.timestamp_query_pool() == VK_NULL_HANDLE ||
        !owner_.timestamp_capability().usable()) {
        return false;
    }
    pass_timestamp_slot_ = slot % VulkanDevice::kGpuTimestampSlots;
    pass_timestamp_count_ = pass_count;
    pass_timestamp_reset_pending_ = true;
    return true;
}

void VulkanCommandList::record_timestamp_begin() {
    const VkQueryPool pool = owner_.timestamp_query_pool();
    if (timestamp_begin_pending_) {
        timestamp_begin_pending_ = false;
        if (timestamp_pair_ != kNoTimestampPair && pool != VK_NULL_HANDLE) {
            vkCmdResetQueryPool(buffer_, pool, timestamp_pair_ * 2, 2);
            vkCmdWriteTimestamp(buffer_, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, pool,
                                timestamp_pair_ * 2);
        }
    }
    if (pass_timestamp_reset_pending_) {
        pass_timestamp_reset_pending_ = false;
        if (pass_timestamp_slot_ != kNoTimestampPair && pass_timestamp_count_ != 0 &&
            pool != VK_NULL_HANDLE) {
            const std::uint32_t first =
                VulkanDevice::gpu_pass_timestamp_pair(pass_timestamp_slot_, 0);
            vkCmdResetQueryPool(buffer_, pool, first * 2, pass_timestamp_count_ * 2);
        }
    }
}

void VulkanCommandList::write_gpu_pass_timestamp(std::uint32_t pass, bool begin) {
    if (!usable() || submitted_ || pass_timestamp_slot_ == kNoTimestampPair ||
        pass_timestamp_count_ == 0 || pass >= pass_timestamp_count_) {
        return;
    }
    if (!recording_) {
        const VkCommandBufferBeginInfo begin_info = one_time_begin_info();
        check_vk(vkBeginCommandBuffer(buffer_, &begin_info),
                 "vkBeginCommandBuffer(pass timestamp)");
        recording_ = true;
        record_timestamp_begin();
    }
    // A managed RenderPassGroup is opened and closed by the executor; a timestamp may not be
    // recorded inside it on every driver, so that pass keeps its CPU timing and no GPU sample.
    if (render_pass_active_) {
        return;
    }
    const VkQueryPool pool = owner_.timestamp_query_pool();
    if (pool == VK_NULL_HANDLE) {
        return;
    }
    const std::uint32_t pair = VulkanDevice::gpu_pass_timestamp_pair(pass_timestamp_slot_, pass);
    vkCmdWriteTimestamp(buffer_, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, pool,
                        pair * 2 + (begin ? 0U : 1U));
    if (!begin) {
        pass_timestamps_recorded_ = true;
    }
}

bool VulkanCommandList::gpu_frame_time_ms(double& out_ms) const {
    // The caller has already observed is_complete(); without WAIT_BIT this is a plain host query
    // of a query pair the GPU finished writing (a zero timeout, never a wait).
    if (!timestamp_recorded_ || !usable()) {
        return false;
    }
    return owner_.read_timestamp_pair(timestamp_pair_, out_ms);
}

bool VulkanCommandList::gpu_pass_time_ms(std::uint32_t pass, double& out_ms) const {
    if (!usable() || !pass_timestamps_recorded_ || pass_timestamp_slot_ == kNoTimestampPair ||
        pass >= pass_timestamp_count_) {
        return false;
    }
    return owner_.read_timestamp_pair(
        VulkanDevice::gpu_pass_timestamp_pair(pass_timestamp_slot_, pass), out_ms);
}

} // namespace tessera::rendering::vulkan
