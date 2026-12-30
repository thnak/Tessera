// SPDX-License-Identifier: MIT
//
// The read-only storage-buffer descriptor set (RHI 1.12, ADR-068 slice 1). One STORAGE_BUFFER
// binding in the fragment stage holds the buffer a shader reads, which is the seam `clip-path`
// needs: a clip set is a variable-length record list, and a push constant cannot hold one.
//
// Each buffer gets its own set, written once when the buffer is first bound and never rewritten: a
// set shared by every buffer is read by frames still on the GPU, which would then see whatever the
// next frame bound, and the per-frame-buffer rotation would protect nothing. Only a buffer's first
// bind allocates. The layout is created only when the device reports a non-zero
// per-stage storage-buffer limit; otherwise `supports_storage_buffers()` is false and the caller
// keeps the push-constant path with its three rounded rectangles (ADR-068 section 5).

#include "vulkan_internal.hpp"

#include <cstdint>
#include <stdexcept>
#include <string>

namespace tessera::rendering::vulkan {

void VulkanDevice::create_storage_buffer_layout() {
    if (storage_buffer_capacity_ == 0) {
        return;
    }

    VkDescriptorSetLayoutBinding binding{};
    binding.binding = 0;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

    VkDescriptorSetLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layout_info.bindingCount = 1;
    layout_info.pBindings = &binding;
    check_vk(vkCreateDescriptorSetLayout(device_, &layout_info, nullptr, &storage_buffer_layout_),
             "vkCreateDescriptorSetLayout(storage buffer)");
}

VkDescriptorSet VulkanDevice::allocate_storage_set(VkDescriptorPool& pool) {
    // Pools of their own, so storage sets never compete with the per-texture sets (issue #480
    // part 1). Freed sets return their space, so any existing pool may have room.
    VkDescriptorSetAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorSetCount = 1;
    allocate.pSetLayouts = &storage_buffer_layout_;
    VkDescriptorSet set = VK_NULL_HANDLE;
    for (const VkDescriptorPool candidate : storage_buffer_pools_) {
        allocate.descriptorPool = candidate;
        const VkResult result = vkAllocateDescriptorSets(device_, &allocate, &set);
        if (result == VK_SUCCESS) {
            pool = candidate;
            return set;
        }
        if (result != VK_ERROR_OUT_OF_POOL_MEMORY && result != VK_ERROR_FRAGMENTED_POOL) {
            check_vk(result, "vkAllocateDescriptorSets(storage buffer)");
        }
    }
    constexpr std::uint32_t kSetsPerPool = 64;
    VkDescriptorPoolSize pool_size{};
    pool_size.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    pool_size.descriptorCount = kSetsPerPool;
    VkDescriptorPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool_info.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    pool_info.maxSets = kSetsPerPool;
    pool_info.poolSizeCount = 1;
    pool_info.pPoolSizes = &pool_size;
    storage_buffer_pools_.reserve(storage_buffer_pools_.size() + 1);
    VkDescriptorPool grown = VK_NULL_HANDLE;
    check_vk(vkCreateDescriptorPool(device_, &pool_info, nullptr, &grown),
             "vkCreateDescriptorPool(storage buffer)");
    storage_buffer_pools_.push_back(grown);
    allocate.descriptorPool = grown;
    check_vk(vkAllocateDescriptorSets(device_, &allocate, &set),
             "vkAllocateDescriptorSets(storage buffer)");
    pool = grown;
    return set;
}

void VulkanDevice::destroy_storage_buffer() {
    if (device_ != VK_NULL_HANDLE) {
        // A pool owns its sets, so destroying it frees both.
        for (const VkDescriptorPool pool : storage_buffer_pools_) {
            vkDestroyDescriptorPool(device_, pool, nullptr);
        }
        if (storage_buffer_layout_ != VK_NULL_HANDLE) {
            vkDestroyDescriptorSetLayout(device_, storage_buffer_layout_, nullptr);
        }
    }
    storage_buffer_pools_.clear();
    storage_buffer_layout_ = VK_NULL_HANDLE;
    storage_buffer_capacity_ = 0;
}

VkDescriptorSet VulkanBuffer::storage_set(VulkanDevice& device) const {
    if (storage_set_ != VK_NULL_HANDLE) {
        return storage_set_;
    }
    storage_set_ = device.allocate_storage_set(storage_pool_);

    VkDescriptorBufferInfo info{};
    info.buffer = buffer_;
    info.offset = 0;
    info.range = VK_WHOLE_SIZE;

    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = storage_set_;
    write.dstBinding = 0;
    write.dstArrayElement = 0;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    write.pBufferInfo = &info;
    vkUpdateDescriptorSets(device.device(), 1, &write, 0, nullptr);
    return storage_set_;
}

void VulkanCommandList::bind_storage_buffer(std::uint32_t slot, const rhi::Buffer& storage) {
    require_usable("bind_storage_buffer");
    if (current_layout_ == VK_NULL_HANDLE) {
        throw std::logic_error("bind_storage_buffer: missing pipeline");
    }
    if (owner_.storage_buffer_layout() == VK_NULL_HANDLE) {
        throw std::runtime_error("bind_storage_buffer: this device has no storage buffers");
    }
    // The storage set is set 1, so the only legal slot is 1. A caller that asks for another slot is
    // asking for a binding the pipeline layout does not declare.
    if (slot != 1) {
        throw std::invalid_argument("bind_storage_buffer: the storage buffer is set 1, not slot " +
                                    std::to_string(slot));
    }
    if (storage.size() == 0) {
        throw std::invalid_argument("bind_storage_buffer: an empty buffer cannot be read");
    }
    const auto& vulkan_buffer = vulkan_cast<const VulkanBuffer>(storage);
    if (vulkan_buffer.usage() != rhi::BufferUsage::Storage) {
        throw std::invalid_argument(
            "bind_storage_buffer: the buffer was not created with BufferUsage::Storage");
    }

    const VkDescriptorSet set = vulkan_buffer.storage_set(owner_);
    // Set 1, not `slot`: set 0 is the sampled-image layout, and the storage set is a separate set
    // so a shader can sample a texture and read the clip records in the same draw (ADR-068).
    vkCmdBindDescriptorSets(buffer_, VK_PIPELINE_BIND_POINT_GRAPHICS, current_layout_, 1, 1, &set,
                            0, nullptr);
}

} // namespace tessera::rendering::vulkan
