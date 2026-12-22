// SPDX-License-Identifier: MIT
//
// Using an imported external texture on Vulkan (RHI 1.35/1.37, issue #1302): the binds, the
// ownership barriers around a list that samples one, and the object lifetimes. The import itself is
// vulkan_external_import.cpp.
//
// The producer's device is outside Vulkan, so the image belongs to VK_QUEUE_FAMILY_EXTERNAL in the
// GENERAL layout between submissions. A list that uses it takes ownership before its first command
// and gives it back after its last one. The acquire half is recorded into a small prologue command
// buffer submitted ahead of the list, which is what lets a caller name the texture from inside an
// open render pass.

#include "vulkan_external_texture.hpp"
#include "vulkan_internal.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <stdexcept>

namespace tessera::rendering::vulkan {
namespace {

VkImageMemoryBarrier ownership_barrier(VkImage image, std::uint32_t queue_family, bool take) {
    VkImageMemoryBarrier barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.srcAccessMask = take ? 0 : VK_ACCESS_SHADER_READ_BIT;
    barrier.dstAccessMask = take ? VK_ACCESS_SHADER_READ_BIT : 0;
    barrier.oldLayout = take ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    barrier.newLayout = take ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_GENERAL;
    barrier.srcQueueFamilyIndex = take ? VK_QUEUE_FAMILY_EXTERNAL : queue_family;
    barrier.dstQueueFamilyIndex = take ? queue_family : VK_QUEUE_FAMILY_EXTERNAL;
    barrier.image = image;
    // The planes of a non-disjoint multi-planar image transition together, as COLOR.
    barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    barrier.subresourceRange.levelCount = 1;
    barrier.subresourceRange.layerCount = 1;
    return barrier;
}

} // namespace

VulkanExternalImage::~VulkanExternalImage() {
    if (!owner.destroyable_epoch(epoch)) {
        return;
    }
    const VkDevice device = owner.device();
    for (std::size_t index = 0; index < sets.size(); ++index) {
        if (sets[index] != VK_NULL_HANDLE) {
            vkFreeDescriptorSets(device, pools[index], 1, &sets[index]);
        }
    }
    // Every destroy call accepts a null handle, so a half-built import unwinds through here too.
    vkDestroySampler(device, sampler, nullptr);
    vkDestroySemaphore(device, fence, nullptr);
    for (const VkImageView view : views) {
        vkDestroyImageView(device, view, nullptr);
    }
    for (const VkImage image : images) {
        vkDestroyImage(device, image, nullptr);
    }
    for (const VkDeviceMemory memory : memories) {
        vkFreeMemory(device, memory, nullptr);
    }
}

VulkanExternalTexture::~VulkanExternalTexture() {
    image_->owner.resource_destroyed();
}

void VulkanExternalTexture::acquire(std::uint64_t producer_value) {
    if (image_->fence != VK_NULL_HANDLE) {
        edges_.acquire(producer_value);
    }
}

std::uint64_t VulkanExternalTexture::release() {
    return edges_.release(); // 0 without a fence: nothing was acquired
}

void VulkanCommandList::use_external_texture(const rhi::ExternalTexture& texture) {
    require_usable("use_external_texture");
    if (submitted_) {
        throw std::logic_error("use_external_texture: the command list was already submitted");
    }
    const auto& external = vulkan_cast<const VulkanExternalTexture>(texture);
    if (external.image()->epoch != epoch_) {
        throw std::runtime_error("use_external_texture: import belongs to a lost device "
                                 "generation");
    }
    const auto used = std::span(externals_).first(external_count_);
    if (std::ranges::find(used, &external) != used.end()) {
        return;
    }
    if (external_count_ == externals_.size()) {
        throw std::runtime_error("use_external_texture: more than 16 external textures in one "
                                 "command list");
    }
    externals_[external_count_++] = &external;
}

void VulkanCommandList::bind_external_texture(std::uint32_t slot,
                                              const rhi::ExternalTexture& texture) {
    require_usable("bind_external_texture");
    if (current_layout_ == VK_NULL_HANDLE || current_pipeline_ == nullptr) {
        throw std::runtime_error("bind_external_texture: missing pipeline");
    }
    if (slot != 0) {
        throw std::invalid_argument(
            "bind_external_texture: the layout declares the sampled image at slot 0 only");
    }
    const auto& external = vulkan_cast<const VulkanExternalTexture>(texture);
    const bool nv12 = rhi::is_yuv_format(external.format());
    if (nv12 != current_pipeline_->samples_nv12()) {
        throw std::logic_error("bind_external_texture: an NV12 texture and a pipeline created with "
                               "nv12_sampled need each other");
    }
    ensure_begun("vkBeginCommandBuffer(external texture)");
    use_external_texture(texture);
    const VulkanExternalImage& image = *external.image();
    vkCmdBindDescriptorSets(buffer_, VK_PIPELINE_BIND_POINT_GRAPHICS, current_layout_, 0, 1,
                            &image.sets[0], 0, nullptr);
    if (nv12) {
        vkCmdBindDescriptorSets(buffer_, VK_PIPELINE_BIND_POINT_GRAPHICS, current_layout_,
                                rhi::kSecondSampledSet, 1, &image.sets[1], 0, nullptr);
    }
    // The external texture occupies the sampled slot, so a render pass on a target that was bound
    // there is legal again, like bind_texture.
    sampled_target_ = nullptr;
}

void VulkanCommandList::record_external_ownership() {
    // Two images each at most: a split picture has one per plane.
    std::array<VkImageMemoryBarrier, 2 * rhi::kMaxExternalTexturesPerList> barriers{};
    const std::uint32_t family = owner_.queue_family();
    const auto fill = [&](bool take) {
        std::uint32_t count = 0;
        for (std::uint32_t index = 0; index < external_count_; ++index) {
            for (const VkImage image : externals_[index]->image()->images) {
                if (image != VK_NULL_HANDLE) {
                    barriers[count++] = ownership_barrier(image, family, take);
                }
            }
        }
        return count;
    };
    const std::uint32_t given = fill(false);
    vkCmdPipelineBarrier(buffer_, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                         VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, given,
                         barriers.data());

    if (resources_.prologue == VK_NULL_HANDLE) {
        VkCommandBufferAllocateInfo allocate_info{};
        allocate_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        allocate_info.commandPool = resources_.pool;
        allocate_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocate_info.commandBufferCount = 1;
        check_vk(vkAllocateCommandBuffers(device_, &allocate_info, &resources_.prologue),
                 "vkAllocateCommandBuffers(external prologue)");
    }
    VkCommandBufferBeginInfo begin_info{};
    begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check_vk(vkBeginCommandBuffer(resources_.prologue, &begin_info),
             "vkBeginCommandBuffer(external prologue)");
    const std::uint32_t taken = fill(true);
    // ALL_COMMANDS as the source chains the barrier behind the submission's fence wait, which is
    // scoped to the same stages.
    vkCmdPipelineBarrier(resources_.prologue, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, taken,
                         barriers.data());
    check_vk(vkEndCommandBuffer(resources_.prologue), "vkEndCommandBuffer(external prologue)");

    resources_.externals.reserve(external_count_);
    for (std::uint32_t index = 0; index < external_count_; ++index) {
        resources_.externals.push_back(externals_[index]->image());
    }
}

} // namespace tessera::rendering::vulkan
