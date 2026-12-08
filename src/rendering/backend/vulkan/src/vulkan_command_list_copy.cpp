// SPDX-License-Identifier: MIT
//
// CommandList::copy_target_region on Vulkan: render-target region -> render-target region with
// vkCmdCopyImage, including the image-layout transitions the RHI contract hides. This is the
// isolated-layer seam of docs/design/gpu/offscreen-layers.md (issue #242). It also holds
// copy_target_to_buffer (the whole-target readback), whose buffer-usage and size checks must match
// the other backends (issue #1492).
//
// Layout bookkeeping: end_render_pass() leaves an offscreen target in TRANSFER_SRC_OPTIMAL, with
// the color write made available to a transfer read. That is exactly the state this operation
// assumes for its source and produces for its destination, so a copy can be chained (copy -> copy
// -> read back) and a later begin_render_pass(LoadOp::Load) transitions from TRANSFER_SRC as usual.
// RHI 1.3 adds a second readable state, SHADER_READ_ONLY_OPTIMAL, for a target bound as a sampled
// texture (vulkan_sampled_target.cpp): a copy that finds its source or destination there
// transitions it back to the transfer state instead of assuming one. RHI 1.25 (ADR-083) lets an
// acquired swapchain image be the destination (the frame target composite) and, with TRANSFER_SRC
// usage, the source (the retention canary), and copies several regions behind one barrier pair.

#include "vulkan_internal.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>

namespace tessera::rendering::vulkan {
namespace {

bool region_fits(const rhi::Scissor& region, rhi::Extent2D extent) {
    if (region.x < 0 || region.y < 0 || region.width == 0 || region.height == 0) {
        return false;
    }
    return static_cast<std::uint64_t>(region.x) + region.width <= extent.width &&
           static_cast<std::uint64_t>(region.y) + region.height <= extent.height;
}

bool offset_region_fits(rhi::Offset2D offset, const rhi::Scissor& region, rhi::Extent2D extent) {
    if (offset.x < 0 || offset.y < 0) {
        return false;
    }
    return static_cast<std::uint64_t>(offset.x) + region.width <= extent.width &&
           static_cast<std::uint64_t>(offset.y) + region.height <= extent.height;
}

// The preconditions both copy entry points share; `what` names the call in the message.
void validate_copy_pair(const VulkanRenderTarget& source, const VulkanRenderTarget& destination,
                        const char* what) {
    const auto fail = [what](const char* reason) {
        throw std::invalid_argument(std::string(what) + ": " + reason);
    };
    if (&source == &destination) {
        // One image cannot be in TRANSFER_SRC and TRANSFER_DST at the same time, and an in-image
        // copy needs GENERAL plus non-overlap checks. Reject it instead of guessing.
        fail("source and destination must be different targets");
    }
    if (source.sample_count() != 1 || destination.sample_count() != 1) {
        fail("multisampled targets are not supported");
    }
    if (source.format() != destination.format()) {
        fail("source and destination formats differ");
    }
    if (source.presentable() && (!source.transfer_source() || destination.presentable())) {
        // A swapchain image is a copy source only with TRANSFER_SRC usage (RHI 1.25
        // supports_present_readback), and only into an offscreen target.
        fail("a swapchain image is not a copy source");
    }
    if (!source.content_initialized()) {
        // A never-rendered target is still UNDEFINED, so there are no pixels to copy.
        throw std::runtime_error(std::string(what) + ": the source target has no rendered content");
    }
}

VkImageCopy image_copy(const rhi::Scissor& region, rhi::Offset2D offset) {
    VkImageCopy copy{};
    copy.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.srcSubresource.mipLevel = 0;
    copy.srcSubresource.baseArrayLayer = 0;
    copy.srcSubresource.layerCount = 1;
    copy.srcOffset = {region.x, region.y, 0};
    copy.dstSubresource = copy.srcSubresource;
    copy.dstOffset = {offset.x, offset.y, 0};
    copy.extent = {region.width, region.height, 1};
    return copy;
}

} // namespace

void VulkanCommandList::copy_target_to_buffer(const rhi::RenderTarget& target,
                                              rhi::Buffer& buffer) {
    if (!usable()) {
        return;
    }
    const auto* vulkan_target = &vulkan_cast<const VulkanRenderTarget>(target);
    auto* vulkan_buffer = &vulkan_cast<VulkanBuffer>(buffer);
    if (vulkan_target->presentable()) {
        throw std::runtime_error("copy_target_to_buffer: swapchain images are not readable");
    }
    // The same two preconditions every other backend enforces (d3d12_command_list_copy.cpp,
    // webgpu_command_list.cpp): a readback buffer, at least as large as the tightly packed image.
    // Without them vkCmdCopyImageToBuffer writes past a too-small buffer or into one without
    // TRANSFER_DST usage, and Vulkan does not enable robust buffer access (issue #1492).
    if (vulkan_buffer->usage() != rhi::BufferUsage::Readback) {
        throw std::invalid_argument("copy_target_to_buffer: the buffer is not a Readback buffer");
    }
    const rhi::Extent2D extent = vulkan_target->extent();
    const std::size_t row_bytes =
        static_cast<std::size_t>(extent.width) * rhi::texture_format_bytes(vulkan_target->format());
    if (vulkan_buffer->size() < row_bytes * extent.height) {
        throw std::invalid_argument("copy_target_to_buffer: the buffer is smaller than the target");
    }

    if (!recording_) {
        VkCommandBufferBeginInfo begin_info{};
        begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check_vk(vkBeginCommandBuffer(buffer_, &begin_info), "vkBeginCommandBuffer(copy)");
        recording_ = true;
        record_timestamp_begin();
    }

    VkBufferImageCopy copy{};
    copy.bufferOffset = 0;
    copy.bufferRowLength = 0;
    copy.bufferImageHeight = 0;
    copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.imageSubresource.mipLevel = 0;
    copy.imageSubresource.baseArrayLayer = 0;
    copy.imageSubresource.layerCount = 1;
    copy.imageExtent = {extent.width, extent.height, 1};

    // The readable image is in TRANSFER_SRC after a render pass, a region copy or a blit; after a
    // bind_sampled_target it is SHADER_READ_ONLY. Read it back through a transition instead of
    // assuming the transfer state, so sampling and readback can alternate on one target (RHI 1.3).
    const VkImageLayout readable_layout = vulkan_target->image_layout();
    if (readable_layout != VK_IMAGE_LAYOUT_UNDEFINED &&
        readable_layout != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL) {
        const LayoutSource from = source_for_layout(readable_layout);
        record_image_transition(buffer_, vulkan_target->readback_image(), readable_layout,
                                VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, from.access,
                                VK_ACCESS_TRANSFER_READ_BIT, from.stage,
                                VK_PIPELINE_STAGE_TRANSFER_BIT);
        vulkan_target->mark_image_layout(VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    }

    vkCmdCopyImageToBuffer(buffer_, vulkan_target->readback_image(),
                           VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, vulkan_buffer->handle(), 1, &copy);
}

void VulkanCommandList::copy_target_region(const rhi::RenderTarget& source,
                                           const rhi::Scissor& source_region,
                                           const rhi::RenderTarget& destination,
                                           rhi::Offset2D destination_offset) {
    if (!usable()) {
        return;
    }
    if (render_pass_active_) {
        throw std::runtime_error("copy_target_region: render pass is still active");
    }
    const auto& vulkan_source = vulkan_cast<const VulkanRenderTarget>(source);
    const auto& vulkan_destination = vulkan_cast<const VulkanRenderTarget>(destination);
    validate_copy_pair(vulkan_source, vulkan_destination, "copy_target_region");
    if (!region_fits(source_region, vulkan_source.extent())) {
        throw std::invalid_argument("copy_target_region: source region exceeds the target");
    }
    if (!offset_region_fits(destination_offset, source_region, vulkan_destination.extent())) {
        throw std::invalid_argument(
            "copy_target_region: destination offset plus region exceeds the target");
    }
    record_target_copy(vulkan_source, vulkan_destination, std::span(&source_region, 1),
                       &destination_offset);
}

void VulkanCommandList::copy_target_regions(const rhi::RenderTarget& source,
                                            std::span<const rhi::Scissor> regions,
                                            const rhi::RenderTarget& destination) {
    if (!usable() || regions.empty()) {
        return;
    }
    if (render_pass_active_) {
        throw std::runtime_error("copy_target_regions: render pass is still active");
    }
    const auto& vulkan_source = vulkan_cast<const VulkanRenderTarget>(source);
    const auto& vulkan_destination = vulkan_cast<const VulkanRenderTarget>(destination);
    validate_copy_pair(vulkan_source, vulkan_destination, "copy_target_regions");
    for (const rhi::Scissor& region : regions) {
        if (!region_fits(region, vulkan_source.extent()) ||
            !region_fits(region, vulkan_destination.extent())) {
            throw std::invalid_argument("copy_target_regions: a region exceeds a target");
        }
    }
    record_target_copy(vulkan_source, vulkan_destination, regions, nullptr);
}

void VulkanCommandList::record_target_copy(const VulkanRenderTarget& source,
                                           const VulkanRenderTarget& destination,
                                           std::span<const rhi::Scissor> regions,
                                           const rhi::Offset2D* offset) {
    if (!recording_) {
        VkCommandBufferBeginInfo begin_info{};
        begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check_vk(vkBeginCommandBuffer(buffer_, &begin_info), "vkBeginCommandBuffer(copy region)");
        recording_ = true;
        record_timestamp_begin();
    }

    // An acquired swapchain image as the source (RHI 1.25 retention canary): its retained contents
    // are in PRESENT_SRC, and the read is scoped to the acquire wait's TRANSFER stage like the
    // composite's write. An offscreen source is normally in TRANSFER_SRC with its write already
    // available to a transfer read (the end_render_pass() or previous-copy barrier). RHI 1.3: a
    // target that was bound as a sampled texture is SHADER_READ_ONLY_OPTIMAL, so make it available
    // to the transfer stage first instead of assuming the transfer state.
    const bool source_presentable = source.presentable();
    if (source_presentable) {
        record_image_transition(
            buffer_, source.image(), VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, 0, VK_ACCESS_TRANSFER_READ_BIT,
            source.frame_sync_pending()
                ? static_cast<VkPipelineStageFlags>(VK_PIPELINE_STAGE_TRANSFER_BIT)
                : static_cast<VkPipelineStageFlags>(VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT),
            VK_PIPELINE_STAGE_TRANSFER_BIT);
    } else if (source.image_layout() != VK_IMAGE_LAYOUT_UNDEFINED &&
               source.image_layout() != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL) {
        const LayoutSource from = source_for_layout(source.image_layout());
        record_image_transition(
            buffer_, source.image(), source.image_layout(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            from.access, VK_ACCESS_TRANSFER_READ_BIT, from.stage, VK_PIPELINE_STAGE_TRANSFER_BIT);
        source.mark_image_layout(VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    }

    // RHI 1.25 (ADR-083): an acquired swapchain image may be the destination (the frame target
    // composite). It is handled exactly like blit_target's presentable destination: PRESENT_SRC or
    // UNDEFINED before, the first write scoped to the acquire wait's TRANSFER stage, PRESENT_SRC
    // after, and the submission becomes the present of that image. PRESENT_SRC, never UNDEFINED,
    // for an image with content is what keeps the pixels a damage-only composite does not copy.
    const bool destination_presentable = destination.presentable();
    if (destination_presentable) {
        const bool waits_for_acquire = destination.frame_sync_pending();
        const VkImageLayout previous = destination.content_initialized()
                                           ? VK_IMAGE_LAYOUT_PRESENT_SRC_KHR
                                           : VK_IMAGE_LAYOUT_UNDEFINED;
        const VkPipelineStageFlags acquire_stage =
            static_cast<VkPipelineStageFlags>(VK_PIPELINE_STAGE_TRANSFER_BIT);
        record_image_transition(
            buffer_, destination.image(), previous, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
            VK_ACCESS_TRANSFER_WRITE_BIT,
            waits_for_acquire
                ? acquire_stage
                : static_cast<VkPipelineStageFlags>(VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT),
            VK_PIPELINE_STAGE_TRANSFER_BIT);
    } else {
        const VkImageLayout destination_previous =
            destination.content_initialized()
                ? (destination.image_layout() == VK_IMAGE_LAYOUT_UNDEFINED
                       ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
                       : destination.image_layout())
                : VK_IMAGE_LAYOUT_UNDEFINED;
        // A destination that was sampled is being overwritten (a write-after-read), so the barrier
        // waits on the shader read it may still be serving; an untouched destination waits on
        // nothing.
        const LayoutSource destination_source = source_for_layout(destination_previous);
        record_image_transition(buffer_, destination.image(), destination_previous,
                                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, destination_source.access,
                                VK_ACCESS_TRANSFER_WRITE_BIT, destination_source.stage,
                                VK_PIPELINE_STAGE_TRANSFER_BIT);
    }

    // Fixed-size batches keep the multi-region copy allocation-free on the frame path.
    constexpr std::size_t kBatch = 16;
    std::array<VkImageCopy, kBatch> batch{};
    std::size_t done = 0;
    while (done < regions.size()) {
        const std::size_t count = (std::min)(kBatch, regions.size() - done);
        for (std::size_t i = 0; i < count; ++i) {
            const rhi::Scissor& region = regions[done + i];
            batch[i] =
                image_copy(region, offset != nullptr ? *offset : rhi::Offset2D{region.x, region.y});
        }
        vkCmdCopyImage(buffer_, source.image(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       destination.image(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       static_cast<std::uint32_t>(count), batch.data());
        done += count;
    }

    if (source_presentable) {
        // Back to PRESENT_SRC, so the image can be presented as it is or written next; the barrier
        // that writes it runs at the TRANSFER stage, after this read. The submission now carries
        // the image's acquire wait and present semaphore, scoped to the transfer stage.
        record_image_transition(buffer_, source.image(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, 0, 0,
                                VK_PIPELINE_STAGE_TRANSFER_BIT,
                                VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
        current_target_ = &source;
        present_written_by_transfer_ = true;
    }
    if (destination_presentable) {
        record_image_transition(buffer_, destination.image(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_ACCESS_TRANSFER_WRITE_BIT, 0,
                                VK_PIPELINE_STAGE_TRANSFER_BIT,
                                VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
        // submit_async() derives the acquire wait and the present semaphore from the written
        // image, exactly as after blit_target into a swapchain image.
        current_target_ = &destination;
        present_written_by_transfer_ = true;
        destination.mark_content_initialized();
        destination.mark_image_layout(VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
        return;
    }
    // The destination becomes readable exactly like an offscreen target after a render pass:
    // TRANSFER_SRC with its transfer write available to a transfer read.
    record_image_transition(buffer_, destination.image(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                            VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                            VK_PIPELINE_STAGE_TRANSFER_BIT);
    destination.mark_content_initialized();
    destination.mark_image_layout(VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
}

} // namespace tessera::rendering::vulkan
