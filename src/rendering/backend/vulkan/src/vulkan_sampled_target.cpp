// SPDX-License-Identifier: MIT
//
// CommandList::bind_sampled_target on Vulkan (RHI 1.3): a render target becomes a texture the
// bound pipeline can read, with the layout transition and the descriptor set the sampler needs.
// This is the capability the glass composite draws with (docs/design/gpu/offscreen-layers.md
// section 5, issue #254); the two-pass blur reads a pooled target, then reads the first pass's
// target while compositing into the frame.
//
// Layout bookkeeping: a target that holds content is in TRANSFER_SRC_OPTIMAL (the state
// end_render_pass(), copy_target_region() and blit_target() leave it in) or in
// SHADER_READ_ONLY_OPTIMAL (the state a previous bind left it in). This file only has to reach
// SHADER_READ_ONLY; every other reader transitions back from whichever state it finds
// (vulkan_command_list.cpp, vulkan_command_list_copy.cpp), so a target can alternate between
// "copied into", "sampled" and "read back" without the RHI exposing a layout.
//
// The transition is recorded outside a render pass by contract: inside a dynamic-rendering
// instance the transfer stage is not a legal barrier scope, so the barrier that chains from the
// transfer read of a copy has to be recorded before the pass opens.

#include "vulkan_internal.hpp"
#include "vulkan_scope_guard.hpp"

#include <stdexcept>

namespace tessera::rendering::vulkan {

// Out-of-line sampled-view accessors (declared in vulkan_internal.hpp): the lazily created
// sampler and descriptor set(s) live until the target dies.
VkSampler VulkanRenderTarget::sampled_sampler() const {
    return sampler_;
}

VkDescriptorSet VulkanRenderTarget::sampled_descriptor_set() const {
    return descriptor_set_;
}

void VulkanRenderTarget::set_sampled_descriptor(VkSampler sampler, VkDescriptorSet descriptor_set,
                                                VkDescriptorPool pool) const {
    sampler_ = sampler;
    descriptor_set_ = descriptor_set;
    descriptor_pool_ = pool;
}

VkDescriptorSet VulkanRenderTarget::second_sampled_descriptor_set() const {
    return second_descriptor_set_;
}

void VulkanRenderTarget::set_second_sampled_descriptor(VkDescriptorSet descriptor_set,
                                                       VkDescriptorPool pool) const {
    second_descriptor_set_ = descriptor_set;
    second_descriptor_pool_ = pool;
}

LayoutSource source_for_layout(VkImageLayout layout) {
    switch (layout) {
    case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
        return LayoutSource{static_cast<VkPipelineStageFlags>(VK_PIPELINE_STAGE_TRANSFER_BIT),
                            static_cast<VkAccessFlags>(VK_ACCESS_TRANSFER_READ_BIT)};
    case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
        return LayoutSource{static_cast<VkPipelineStageFlags>(VK_PIPELINE_STAGE_TRANSFER_BIT),
                            static_cast<VkAccessFlags>(VK_ACCESS_TRANSFER_WRITE_BIT)};
    case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
        return LayoutSource{
            static_cast<VkPipelineStageFlags>(VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT),
            static_cast<VkAccessFlags>(VK_ACCESS_SHADER_READ_BIT)};
    case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
        return LayoutSource{
            static_cast<VkPipelineStageFlags>(VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT),
            static_cast<VkAccessFlags>(VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT)};
    default:
        break;
    }
    return LayoutSource{};
}

VkDescriptorSet VulkanDevice::sampled_descriptor(const VulkanRenderTarget& target) {
    if (target.sampled_descriptor_set() != VK_NULL_HANDLE) {
        return target.sampled_descriptor_set();
    }
    // One sampler per target, built from the state the target was created with. No mip levels, so
    // no LOD bias or anisotropy: a sampled target is read at level 0 with exactly the filter and
    // address mode its descriptor asked for.
    VkSamplerCreateInfo sampler_info{};
    sampler_info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sampler_info.magFilter = to_vk_filter(target.filter());
    sampler_info.minFilter = sampler_info.magFilter;
    sampler_info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sampler_info.addressModeU = to_vk_address(target.address());
    sampler_info.addressModeV = sampler_info.addressModeU;
    sampler_info.addressModeW = sampler_info.addressModeU;
    sampler_info.maxLod = 0;
    VkSampler sampler = VK_NULL_HANDLE;
    check_vk(vkCreateSampler(device_, &sampler_info, nullptr, &sampler), "vkCreateSampler(target)");
    ScopeGuard sampler_guard([&] { vkDestroySampler(device_, sampler, nullptr); });

    VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
    VkDescriptorSet descriptor_set =
        allocate_descriptor_set("bind_sampled_target", descriptor_pool);
    ScopeGuard set_guard(
        [&] { vkFreeDescriptorSets(device_, descriptor_pool, 1, &descriptor_set); });

    VkDescriptorImageInfo image{};
    image.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    image.imageView = target.sampled_view();
    image.sampler = sampler;

    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = descriptor_set;
    write.dstBinding = 0;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &image;
    vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);

    // The target owns the pair from here; its destructor frees them.
    target.set_sampled_descriptor(sampler, descriptor_set, descriptor_pool);
    sampler_guard.dismiss();
    set_guard.dismiss();
    return descriptor_set;
}

VkDescriptorSet VulkanDevice::second_sampled_descriptor(const VulkanRenderTarget& target) {
    if (target.second_sampled_descriptor_set() != VK_NULL_HANDLE) {
        return target.second_sampled_descriptor_set();
    }
    // The sampler is the primary view's (same filter/address state, fixed at creation), so a
    // target that has never been bound at slot 0 creates it through the primary path first.
    (void)sampled_descriptor(target);
    VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
    VkDescriptorSet descriptor_set = allocate_descriptor_set_for_layout(
        "bind_sampled_target(1)", second_sampled_layout_, descriptor_pool);
    ScopeGuard set_guard(
        [&] { vkFreeDescriptorSets(device_, descriptor_pool, 1, &descriptor_set); });

    VkDescriptorImageInfo image{};
    image.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    image.imageView = target.sampled_view();
    image.sampler = target.sampled_sampler();

    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = descriptor_set;
    write.dstBinding = 0;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &image;
    vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);

    target.set_second_sampled_descriptor(descriptor_set, descriptor_pool);
    set_guard.dismiss();
    return descriptor_set;
}

void VulkanDevice::create_second_sampled_layout() {
    if (second_sampled_layout_ != VK_NULL_HANDLE) {
        return;
    }
    // One COMBINED_IMAGE_SAMPLER binding, the same shape as the primary sampled-image layout
    // (create_descriptor_layout): the second image a `second_sampled` pipeline reads (RHI 1.27).
    VkDescriptorSetLayoutBinding binding{};
    binding.binding = 0;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

    VkDescriptorSetLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layout_info.bindingCount = 1;
    layout_info.pBindings = &binding;
    check_vk(vkCreateDescriptorSetLayout(device_, &layout_info, nullptr, &second_sampled_layout_),
             "vkCreateDescriptorSetLayout(second sampled)");
}

void VulkanDevice::destroy_second_sampled_layout() {
    if (device_ != VK_NULL_HANDLE && second_sampled_layout_ != VK_NULL_HANDLE) {
        vkDestroyDescriptorSetLayout(device_, second_sampled_layout_, nullptr);
    }
    second_sampled_layout_ = VK_NULL_HANDLE;
}

void VulkanCommandList::bind_sampled_target(std::uint32_t slot, const rhi::RenderTarget& target) {
    if (!usable()) {
        return;
    }
    if (render_pass_active_) {
        // A dynamic-rendering instance cannot scope a barrier to the transfer stage, so the layout
        // transition a sampled bind records would be invalid here.
        throw std::logic_error("bind_sampled_target: render pass is still active");
    }
    const auto* vulkan_target = &vulkan_cast<const VulkanRenderTarget>(target);
    if (vulkan_target->presentable()) {
        throw std::invalid_argument(
            "bind_sampled_target: a swapchain image is not samplable (it is created for color "
            "attachment/transfer-dst; sampling one is a swapchain-usage decision)");
    }
    if (!vulkan_target->content_initialized()) {
        // A never-written target is still UNDEFINED: there are no pixels to sample.
        throw std::invalid_argument("bind_sampled_target: the target has no rendered content");
    }
    if (current_layout_ == VK_NULL_HANDLE) {
        throw std::runtime_error("bind_sampled_target: missing pipeline");
    }

    if (!recording_) {
        VkCommandBufferBeginInfo begin_info{};
        begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check_vk(vkBeginCommandBuffer(buffer_, &begin_info),
                 "vkBeginCommandBuffer(sampled target)");
        recording_ = true;
        record_timestamp_begin();
    }

    // The readable image is the 1-sample one (the resolve image for a 4x target).
    if (vulkan_target->image_layout() != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) {
        const VkImageLayout previous = vulkan_target->image_layout() == VK_IMAGE_LAYOUT_UNDEFINED
                                           ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
                                           : vulkan_target->image_layout();
        const LayoutSource from = source_for_layout(previous);
        record_image_transition(buffer_, vulkan_target->readback_image(), previous,
                                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, from.access,
                                VK_ACCESS_SHADER_READ_BIT, from.stage,
                                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        vulkan_target->mark_image_layout(VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
    // Slot 0 is the primary sampled image (set 0); slot 1 is the second sampled image (set
    // kSecondSampledSet, RHI 1.27). Any other slot names no set any layout declares.
    if (slot > 1) {
        throw std::invalid_argument("bind_sampled_target: slot " + std::to_string(slot) +
                                    " names no sampled set (0 is primary, 1 is second)");
    }
    const VkDescriptorSet descriptor_set = slot == 1
                                               ? owner_.second_sampled_descriptor(*vulkan_target)
                                               : owner_.sampled_descriptor(*vulkan_target);
    const std::uint32_t first_set = slot == 1 ? rhi::kSecondSampledSet : slot;
    vkCmdBindDescriptorSets(buffer_, VK_PIPELINE_BIND_POINT_GRAPHICS, current_layout_, first_set, 1,
                            &descriptor_set, 0, nullptr);
    sampled_target_ = vulkan_target;
}

} // namespace tessera::rendering::vulkan
