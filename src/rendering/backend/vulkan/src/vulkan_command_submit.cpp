// SPDX-License-Identifier: MIT
//
// Submission of the Vulkan command list (submit_async/submit/is_complete/wait, RHI 1.28 draw-3D
// slice 3 split): recording lives in vulkan_command_list.cpp, submission here, because the file
// was at its size ceiling. The swapchain frame-pacing waits/signals are derived from the target
// the list wrote, exactly as the recording path published them.

#include "vulkan_external_texture.hpp"
#include "vulkan_internal.hpp"
#include "vulkan_swapchain.hpp"

#include <array>
#include <cstdint>

namespace tessera::rendering::vulkan {
namespace {
// The synchronous submit is documented as offscreen/readback only, but even that path must not wait
// forever on a wedged device (ADR-021).
constexpr std::uint64_t kSyncSubmitWaitMs = 60'000;
constexpr std::uint64_t kNanosecondsPerMillisecond = 1'000'000;
} // namespace

void VulkanCommandList::submit_async() {
    if (!recording_ || submitted_) {
        return;
    }
    if (!usable()) {
        submitted_ = true;
        return;
    }
    if (render_pass_active_) {
        throw std::runtime_error("submit: render pass is still active");
    }
    // Close the frame's GPU interval before ending the buffer. ALL_COMMANDS makes the end value
    // wait for every recorded command (a TOP_OF_PIPE/BOTTOM_OF_PIPE pair can be observed before
    // the work on some implementations), and the begin value was recorded at the first command.
    if (timestamp_pair_ != kNoTimestampPair && owner_.timestamp_query_pool() != VK_NULL_HANDLE) {
        record_timestamp_begin();
        vkCmdWriteTimestamp(buffer_, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                            owner_.timestamp_query_pool(), timestamp_pair_ * 2 + 1);
        timestamp_recorded_ = true;
    }
    if (owner_.consume_injected_fault(InjectedDeviceFault::DeviceLostOnSubmit)) {
        owner_.mark_device_lost();
        submitted_ = true;
        return;
    }

    if (external_count_ > 0) {
        record_external_ownership();
    }
    const VkResult end_result = vkEndCommandBuffer(buffer_);
    if (end_result == VK_ERROR_DEVICE_LOST) {
        owner_.mark_device_lost();
        submitted_ = true;
        return;
    }
    check_vk(end_result, "vkEndCommandBuffer");

    VkSubmitInfo submit_info{};
    submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    // The external-texture prologue, when there is one, executes ahead of the list.
    const std::array<VkCommandBuffer, 2> command_buffers{resources_.prologue, buffer_};
    submit_info.commandBufferCount = external_count_ > 0 ? 2 : 1;
    submit_info.pCommandBuffers = &command_buffers[external_count_ > 0 ? 0 : 1];

    // Rendering to a swapchain image participates in the swapchain's frame pacing: the submission
    // waits on the slot's binary acquire semaphore (image acquisition never blocks the CPU) and
    // signals the timeline value that makes the slot reusable by a counter query
    // (docs/design/gpu/frames.md section 5.1). Offscreen targets publish no binding and keep the
    // blocking fence path.
    const bool presentable = current_target_ != nullptr && current_target_->presentable();
    // Acquire + render-finished, plus one fence edge per external texture (RHI 1.35).
    constexpr std::size_t kSyncCapacity = 2 + rhi::kMaxExternalTexturesPerList;
    std::array<VkSemaphore, kSyncCapacity> wait_semaphores{};
    std::array<VkPipelineStageFlags, kSyncCapacity> wait_stages{};
    std::array<std::uint64_t, kSyncCapacity> wait_values{};
    std::array<VkSemaphore, kSyncCapacity> signal_semaphores{};
    std::array<std::uint64_t, kSyncCapacity> signal_values{};
    std::uint32_t wait_count = 0;
    std::uint32_t signal_count = 0;

    bool timeline_signaled = false;
    if (presentable && current_target_->frame_sync_pending()) {
        const FrameSyncBinding& binding = current_target_->frame_sync();
        if (binding.acquire != VK_NULL_HANDLE) {
            // The acquisition is waited for before the (first) write to the image: the color
            // attachment output of a render pass, or the transfer stage of a resample blit. No
            // earlier stage touches the image.
            wait_stages[wait_count] =
                present_written_by_transfer_
                    ? static_cast<VkPipelineStageFlags>(VK_PIPELINE_STAGE_TRANSFER_BIT)
                    : static_cast<VkPipelineStageFlags>(
                          VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
            wait_semaphores[wait_count++] = binding.acquire;
        }
        if (binding.timeline != VK_NULL_HANDLE) {
            signal_semaphores[signal_count] = binding.timeline;
            signal_values[signal_count] = binding.value;
            ++signal_count;
            timeline_signaled = true;
        }
    }
    // A second render to the same image before present must not signal its binary semaphore again.
    const VkSemaphore render_finished = presentable && !current_target_->render_pending()
                                            ? current_target_->render_finished_semaphore()
                                            : VK_NULL_HANDLE;
    if (render_finished != VK_NULL_HANDLE) {
        signal_semaphores[signal_count++] = render_finished;
    }
    // External texture fence edges (RHI 1.35, issue #1302): acquire() queued a wait on the
    // producer's timeline value, release() a signal for the renderer's value. They ride the
    // submission of the list that uses the texture and are consumed once.
    bool timeline_edges = timeline_signaled;
    for (std::uint32_t index = 0; index < external_count_; ++index) {
        const rhi::ExternalFenceEdges::Pending edges = externals_[index]->take_edges();
        const VkSemaphore fence = externals_[index]->image()->fence;
        if (edges.wait) {
            wait_stages[wait_count] = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
            wait_semaphores[wait_count] = fence;
            wait_values[wait_count] = *edges.wait;
            ++wait_count;
            timeline_edges = true;
        }
        if (edges.signal) {
            signal_semaphores[signal_count] = fence;
            signal_values[signal_count] = *edges.signal;
            ++signal_count;
            timeline_edges = true;
        }
    }

    VkTimelineSemaphoreSubmitInfo timeline_info{};
    if (timeline_edges) {
        timeline_info.sType = VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO;
        // Binary semaphores in the same submission ignore their value entry, so the zeroed waits
        // are the documented encoding for them.
        timeline_info.waitSemaphoreValueCount = wait_count;
        timeline_info.pWaitSemaphoreValues = wait_count > 0 ? wait_values.data() : nullptr;
        timeline_info.signalSemaphoreValueCount = signal_count;
        timeline_info.pSignalSemaphoreValues = signal_values.data();
        submit_info.pNext = &timeline_info;
    }
    if (wait_count > 0) {
        submit_info.waitSemaphoreCount = wait_count;
        submit_info.pWaitSemaphores = wait_semaphores.data();
        submit_info.pWaitDstStageMask = wait_stages.data();
    }
    if (signal_count > 0) {
        submit_info.signalSemaphoreCount = signal_count;
        submit_info.pSignalSemaphores = signal_semaphores.data();
    }

    const VkResult submit_result = vkQueueSubmit(queue_, 1, &submit_info, resources_.fence);
    if (submit_result == VK_ERROR_DEVICE_LOST) {
        // D7: loss is state, not an exception. The caller polls Device::status() and recovers.
        owner_.mark_device_lost();
        submitted_ = true;
        return;
    }
    check_vk(submit_result, "vkQueueSubmit");
    if (render_finished != VK_NULL_HANDLE) {
        current_target_->set_render_pending(true);
    }
    if (timeline_signaled) {
        // The value is now on the queue; the swapchain frees the slot when the counter reaches it.
        current_target_->mark_frame_submitted();
    }

    submitted_ = true;
}

// Blocking by contract: offscreen rendering, readback and golden tests rely on the result being
// complete on return. The UI frame path uses submit_async() instead. The wait is bounded (ADR-021):
// a device loss returns immediately as Lost state, a wedged fence reports incomplete instead of
// waiting forever.
void VulkanCommandList::submit() {
    submit_async();
    if (!submitted_ || complete_) {
        return;
    }
    if (!usable()) {
        return;
    }
    const std::uint64_t timeout_ns = kSyncSubmitWaitMs * kNanosecondsPerMillisecond;
    const VkResult result = vkWaitForFences(device_, 1, &resources_.fence, VK_TRUE, timeout_ns);
    if (result == VK_ERROR_DEVICE_LOST) {
        owner_.mark_device_lost();
        return;
    }
    if (result == VK_SUCCESS) {
        complete_ = true;
    }
}

bool VulkanCommandList::is_complete() const {
    if (!submitted_ || !usable()) {
        return false;
    }
    if (complete_) {
        return true;
    }
    if (owner_.consume_injected_fault(InjectedDeviceFault::DeviceLostOnFenceWait)) {
        owner_.mark_device_lost();
        return false;
    }
    // Anything but "still running" means the submission no longer uses the buffer; on a lost
    // device it never will, and reporting incomplete forever would hang pollers.
    const VkResult status = vkGetFenceStatus(device_, resources_.fence);
    if (status == VK_ERROR_DEVICE_LOST) {
        owner_.mark_device_lost();
        return false;
    }
    complete_ = status != VK_NOT_READY;
    return complete_;
}

bool VulkanCommandList::wait(std::uint64_t timeout_ms) {
    if (!submitted_ || !usable()) {
        return false;
    }
    if (complete_) {
        return true;
    }
    if (owner_.consume_injected_fault(InjectedDeviceFault::DeviceLostOnFenceWait)) {
        owner_.mark_device_lost();
        return false;
    }
    const std::uint64_t timeout_ns = timeout_ms > UINT64_MAX / kNanosecondsPerMillisecond
                                         ? UINT64_MAX
                                         : timeout_ms * kNanosecondsPerMillisecond;
    const VkResult result = vkWaitForFences(device_, 1, &resources_.fence, VK_TRUE, timeout_ns);
    if (result == VK_ERROR_DEVICE_LOST) {
        owner_.mark_device_lost();
        return false;
    }
    complete_ = result == VK_SUCCESS;
    return complete_;
}

} // namespace tessera::rendering::vulkan
