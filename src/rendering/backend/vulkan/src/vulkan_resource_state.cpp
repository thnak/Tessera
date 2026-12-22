// SPDX-License-Identifier: MIT
//
// Abstract resource-state transitions on Vulkan (RHI 1.31, ADR-146, issue #1854): the frame graph
// derives the transitions; this file maps them to one image/buffer memory barrier per entry. The
// stages are deliberately conservative (ALL_COMMANDS) with the exact access masks per state: the
// graph already ordered passes, so the barrier only has to express the dependency.

#include "vulkan_internal.hpp"
#include "vulkan_memory_category.hpp"

#include <algorithm>
#include <stdexcept>

namespace tessera::rendering::vulkan {
namespace {

VkImageLayout layout_for(rhi::ResourceState state) {
    switch (state) {
    case rhi::ResourceState::Undefined:
        return VK_IMAGE_LAYOUT_UNDEFINED;
    case rhi::ResourceState::ShaderRead:
        return VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    case rhi::ResourceState::ColorAttachment:
        return VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    case rhi::ResourceState::DepthAttachment:
        return VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    case rhi::ResourceState::TransferSrc:
        return VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    case rhi::ResourceState::TransferDst:
        return VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    case rhi::ResourceState::StorageRead:
    case rhi::ResourceState::StorageWrite:
        return VK_IMAGE_LAYOUT_GENERAL;
    case rhi::ResourceState::Present:
        return VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    }
    return VK_IMAGE_LAYOUT_UNDEFINED;
}

VkAccessFlags access_for(rhi::ResourceState state) {
    switch (state) {
    case rhi::ResourceState::Undefined:
    case rhi::ResourceState::Present:
        return 0;
    case rhi::ResourceState::ShaderRead:
        return VK_ACCESS_SHADER_READ_BIT;
    case rhi::ResourceState::ColorAttachment:
        return VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    case rhi::ResourceState::DepthAttachment:
        return VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
               VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    case rhi::ResourceState::TransferSrc:
        return VK_ACCESS_TRANSFER_READ_BIT;
    case rhi::ResourceState::TransferDst:
        return VK_ACCESS_TRANSFER_WRITE_BIT;
    case rhi::ResourceState::StorageRead:
        return VK_ACCESS_SHADER_READ_BIT;
    case rhi::ResourceState::StorageWrite:
        return VK_ACCESS_SHADER_WRITE_BIT;
    }
    return 0;
}

VkPipelineStageFlags stage_for(rhi::ResourceState state) {
    return state == rhi::ResourceState::Undefined
               ? static_cast<VkPipelineStageFlags>(VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT)
               : static_cast<VkPipelineStageFlags>(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
}

VkAccessFlags access_for_layout(VkImageLayout layout) {
    switch (layout) {
    case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
        return VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
        return VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
               VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
        return VK_ACCESS_TRANSFER_READ_BIT;
    case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
        return VK_ACCESS_TRANSFER_WRITE_BIT;
    case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
        return VK_ACCESS_SHADER_READ_BIT;
    case VK_IMAGE_LAYOUT_GENERAL:
        return VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
    default:
        return 0;
    }
}

VkPipelineStageFlags stage_for_layout(VkImageLayout layout) {
    return layout == VK_IMAGE_LAYOUT_UNDEFINED
               ? static_cast<VkPipelineStageFlags>(VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT)
               : static_cast<VkPipelineStageFlags>(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
}

void record_level_transition(VkCommandBuffer command_buffer, VkImage image,
                             VkImageAspectFlags aspect, std::uint32_t levels,
                             rhi::ResourceState before, rhi::ResourceState after) {
    VkImageMemoryBarrier barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.oldLayout = layout_for(before);
    barrier.newLayout = layout_for(after);
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange.aspectMask = aspect;
    barrier.subresourceRange.levelCount = levels;
    barrier.subresourceRange.layerCount = 1;
    barrier.srcAccessMask = access_for(before);
    barrier.dstAccessMask = access_for(after);
    vkCmdPipelineBarrier(command_buffer, stage_for(before), stage_for(after), 0, 0, nullptr, 0,
                         nullptr, 1, &barrier);
}

} // namespace

void VulkanCommandList::transition_resources(
    std::span<const rhi::ResourceStateTransition> transitions) {
    require_usable("transition_resources");
    if (render_pass_active_) {
        throw std::logic_error("transition_resources: recorded outside a render pass");
    }
    if (transitions.empty()) {
        return;
    }
    for (const rhi::ResourceStateTransition& transition : transitions) {
        rhi::validate_resource_state_transition(
            transition, transition.target != nullptr ? transition.target->presentable() : false);
    }
    ensure_recording("transition_resources");
    for (const rhi::ResourceStateTransition& transition : transitions) {
        if (transition.external != nullptr) {
            // Its barriers bracket the whole list (vulkan_external_texture.cpp); a declared read
            // that is already ShaderRead still has to take the texture from its producer.
            use_external_texture(*transition.external);
            continue;
        }
        if (transition.before == transition.after) {
            continue;
        }
        if (transition.target != nullptr) {
            const auto& target = vulkan_cast<const VulkanRenderTarget>(*transition.target);
            const bool depth_state = transition.before == rhi::ResourceState::DepthAttachment ||
                                     transition.after == rhi::ResourceState::DepthAttachment;
            if (depth_state && target.has_depth()) {
                VkImageMemoryBarrier barrier{};
                barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                barrier.oldLayout = layout_for(transition.before);
                barrier.newLayout = layout_for(transition.after);
                barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                barrier.image = target.depth_image();
                barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
                barrier.subresourceRange.levelCount = 1;
                barrier.subresourceRange.layerCount = 1;
                barrier.srcAccessMask = access_for(transition.before);
                barrier.dstAccessMask = access_for(transition.after);
                vkCmdPipelineBarrier(buffer_, stage_for(transition.before),
                                     stage_for(transition.after), 0, 0, nullptr, 0, nullptr, 1,
                                     &barrier);
                continue;
            }
            // A multisampled target is only the color attachment while a pass renders into it;
            // every other state (including leaving the attachment) observes the resolved 1-sample
            // image.
            const bool enters_attachment = transition.after == rhi::ResourceState::ColorAttachment;
            const VkImage image = target.sample_count() > 1 && enters_attachment
                                      ? target.image()
                                      : target.readback_image();
            // The backend's own pass/copy paths leave the readable image in a tracked layout that
            // can differ from the graph's abstract state (end_render_pass leaves it TRANSFER_SRC
            // while a graph pass writes ColorAttachment). When leaving or not entering an
            // attachment, use the tracked layout and its matching source access/stage so the
            // barrier never names a stale previous layout or an incompatible source access.
            VkImageLayout old_layout = layout_for(transition.before);
            VkAccessFlags src_access = access_for(transition.before);
            VkPipelineStageFlags src_stage = stage_for(transition.before);
            if (!enters_attachment) {
                const VkImageLayout tracked = target.image_layout();
                if (tracked != VK_IMAGE_LAYOUT_UNDEFINED) {
                    old_layout = tracked;
                    src_access = access_for_layout(tracked);
                    src_stage = stage_for_layout(tracked);
                }
            }
            record_image_transition(buffer_, image, old_layout, layout_for(transition.after),
                                    src_access, access_for(transition.after), src_stage,
                                    stage_for(transition.after));
            target.mark_image_layout(layout_for(transition.after));
        } else if (transition.texture != nullptr) {
            const auto& texture = vulkan_cast<const VulkanTexture>(*transition.texture);
            record_level_transition(buffer_, texture.image(), VK_IMAGE_ASPECT_COLOR_BIT,
                                    std::max<std::uint32_t>(texture.levels(), 1U),
                                    transition.before, transition.after);
        } else {
            const auto& buffer = vulkan_cast<const VulkanBuffer>(*transition.buffer);
            VkBufferMemoryBarrier barrier{};
            barrier.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
            barrier.srcAccessMask = access_for(transition.before);
            barrier.dstAccessMask = access_for(transition.after);
            barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.buffer = buffer.handle();
            barrier.offset = 0;
            barrier.size = VK_WHOLE_SIZE;
            vkCmdPipelineBarrier(buffer_, stage_for(transition.before), stage_for(transition.after),
                                 0, 0, nullptr, 1, &barrier, 0, nullptr);
        }
    }
}

} // namespace tessera::rendering::vulkan
