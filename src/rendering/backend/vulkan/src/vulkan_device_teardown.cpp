// SPDX-License-Identifier: MIT
//
// Vulkan device teardown (ADR-099 slice 3 split): the descriptor layout the device creates with
// its generation, and the final destroy() that releases every handle in dependency order.
// Instance/device selection and creation live in vulkan_instance.cpp.

#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "vulkan_internal.hpp"

namespace tessera::rendering::vulkan {

void VulkanDevice::create_descriptor_layout() {
    VkDescriptorSetLayoutBinding binding{};
    binding.binding = 0;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

    VkDescriptorSetLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layout_info.bindingCount = 1;
    layout_info.pBindings = &binding;
    check_vk(vkCreateDescriptorSetLayout(device_, &layout_info, nullptr, &descriptor_set_layout_),
             "vkCreateDescriptorSetLayout");
}

void VulkanDevice::destroy() {
    if (device_ != VK_NULL_HANDLE && status_ == rhi::DeviceStatus::Ready) {
        (void)vkDeviceWaitIdle(device_);
        // Frees staging buffers and runs deferred destruction while the allocator still exists.
        drain_uploads();
        destroy_command_resources();
        destroy_device_objects();
    } else {
        // Lost device: child handles died with it, so only bookkeeping is dropped. A simulated
        // loss keeps the old device valid, so its wrappers can still release handles normally.
        if (simulated_loss_ && device_ != VK_NULL_HANDLE) {
            (void)vkDeviceWaitIdle(device_);
            drain_uploads();
            destroy_command_resources();
            destroy_device_objects();
        } else {
            pending_uploads_.clear();
            retired_.clear();
            free_commands_.clear();
            inflight_commands_.clear();
            allocator_ = nullptr;
            if (device_ != VK_NULL_HANDLE) {
                vkDestroyDevice(device_, nullptr);
                device_ = VK_NULL_HANDLE;
            }
            physical_device_ = VK_NULL_HANDLE;
            queue_ = VK_NULL_HANDLE;
            pipeline_cache_ = VK_NULL_HANDLE;
        }
    }
    if (debug_messenger_ != VK_NULL_HANDLE && instance_ != VK_NULL_HANDLE) {
        vkDestroyDebugUtilsMessengerEXT(instance_, debug_messenger_, nullptr);
        debug_messenger_ = VK_NULL_HANDLE;
    }
    if (instance_ != VK_NULL_HANDLE) {
        vkDestroyInstance(instance_, nullptr);
        instance_ = VK_NULL_HANDLE;
    }
}

} // namespace tessera::rendering::vulkan
