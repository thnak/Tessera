// SPDX-License-Identifier: MIT
//
// RHI 1.35 (issue #1302): external texture import for the Vulkan backend. On Windows this imports a
// shared D3D11 texture (an NT handle) through VK_KHR_external_memory_win32 and its shared timeline
// fence through VK_KHR_external_semaphore_win32; every other build reports unsupported, because the
// capability must name an interop the device actually enabled. There is no fallback copy.
//
// The Windows path is compiled by the Windows lane and is not runtime-verified on a Linux host: the
// capabilities and the refusal paths are, and the device/queue plumbing it touches is shared with
// every platform.

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "vulkan_internal.hpp"
#include "vulkan_scope_guard.hpp"

#include <array>
#include <cstdint>
#include <stdexcept>
#include <utility>

namespace tessera::rendering::vulkan {

void VulkanDevice::probe_external_texture_capabilities() {
    external_caps_ = rhi::ExternalTextureCaps{};
    if (physical_device_ == VK_NULL_HANDLE || device_ == VK_NULL_HANDLE) {
        return;
    }
    // Only a Windows build can have enabled the Win32 interop extensions (vulkan_instance.cpp), so
    // every other host answers "nothing" rather than a capability it cannot honour.
    if (!external_memory_win32_enabled_) {
        return;
    }
    external_caps_.d3d11_texture = true;
    external_caps_.bgra8 = true;
    external_caps_.rgba8 = true;
    // The renderer signals the producer's timeline fence through an imported semaphore.
    external_caps_.fence_sync = external_semaphore_win32_enabled_;
    VkFormatProperties properties{};
    vkGetPhysicalDeviceFormatProperties(physical_device_, VK_FORMAT_G8_B8R8_2PLANE_420_UNORM,
                                        &properties);
    external_caps_.nv12 =
        (properties.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) != 0;
    // The Y/UV plane sampler path is not implemented in this slice (issue #1302 item 4), so the
    // capability says so instead of claiming a bind that would throw at draw time.
    external_caps_.nv12_sampling = false;
}

#if defined(_WIN32)
namespace {

// The Vulkan format a producer's texture maps to. NV12 is the two-plane 4:2:0 multi-planar format.
[[nodiscard]] VkFormat external_vk_format(rhi::ExternalTextureFormat format) {
    switch (format) {
    case rhi::ExternalTextureFormat::Bgra8Unorm:
        return VK_FORMAT_B8G8R8A8_UNORM;
    case rhi::ExternalTextureFormat::Rgba8Unorm:
        return VK_FORMAT_R8G8B8A8_UNORM;
    case rhi::ExternalTextureFormat::Nv12:
        return VK_FORMAT_G8_B8R8_2PLANE_420_UNORM;
    }
    return VK_FORMAT_UNDEFINED;
}

[[nodiscard]] bool format_supported(const rhi::ExternalTextureCaps& caps,
                                    rhi::ExternalTextureFormat format) {
    switch (format) {
    case rhi::ExternalTextureFormat::Bgra8Unorm:
        return caps.bgra8;
    case rhi::ExternalTextureFormat::Rgba8Unorm:
        return caps.rgba8;
    case rhi::ExternalTextureFormat::Nv12:
        return caps.nv12;
    }
    return false;
}

// One imported external texture. The handles are created by import_external_texture(); the
// destructor releases them, except on a real device loss where they died with the device.
class VulkanExternalTexture final : public rhi::ExternalTexture {
public:
    VulkanExternalTexture(VulkanDevice& owner, std::uint32_t epoch, VkDevice device,
                          rhi::ExternalTextureDesc desc, VkImage image, VkDeviceMemory memory,
                          std::array<VkImageView, 2> views, VkSampler sampler,
                          VkDescriptorSet descriptor_set, VkDescriptorPool descriptor_pool,
                          VkSemaphore fence)
        : owner_(owner),
          epoch_(epoch),
          device_(device),
          desc_(desc),
          image_(image),
          memory_(memory),
          views_(views),
          sampler_(sampler),
          descriptor_set_(descriptor_set),
          descriptor_pool_(descriptor_pool),
          fence_(fence) {}

    ~VulkanExternalTexture() override {
        if (owner_.destroyable_epoch(epoch_)) {
            if (descriptor_set_ != VK_NULL_HANDLE && descriptor_pool_ != VK_NULL_HANDLE) {
                vkFreeDescriptorSets(device_, descriptor_pool_, 1, &descriptor_set_);
            }
            if (sampler_ != VK_NULL_HANDLE) {
                vkDestroySampler(device_, sampler_, nullptr);
            }
            if (fence_ != VK_NULL_HANDLE) {
                vkDestroySemaphore(device_, fence_, nullptr);
            }
            for (const VkImageView view : views_) {
                if (view != VK_NULL_HANDLE) {
                    vkDestroyImageView(device_, view, nullptr);
                }
            }
            if (image_ != VK_NULL_HANDLE) {
                vkDestroyImage(device_, image_, nullptr);
            }
            if (memory_ != VK_NULL_HANDLE) {
                vkFreeMemory(device_, memory_, nullptr);
            }
        }
        owner_.resource_destroyed();
    }

    [[nodiscard]] rhi::Extent2D extent() const override {
        return desc_.extent;
    }
    [[nodiscard]] rhi::ExternalTextureFormat format() const override {
        return desc_.format;
    }
    [[nodiscard]] rhi::YuvColorInfo color() const override {
        return desc_.color;
    }

    void acquire(std::uint64_t producer_value) override {
        last_acquired_ = producer_value;
        acquired_ = true;
        if (fence_ != VK_NULL_HANDLE) {
            owner_.external_sync().queue_wait(fence_, producer_value);
        }
    }
    [[nodiscard]] std::uint64_t release() override {
        if (fence_ == VK_NULL_HANDLE || !acquired_) {
            return 0;
        }
        const std::uint64_t value = last_acquired_ + 1;
        owner_.external_sync().queue_signal(fence_, value);
        return value;
    }

    [[nodiscard]] VkDescriptorSet descriptor_set() const {
        return descriptor_set_;
    }

    // The one layout transition the first sample needs. The external producer's bytes are preserved
    // because the memory is external; the transition only makes Vulkan's layout match. Recorded at
    // bind time, outside a render pass by the RHI contract, so the same submission carries the
    // acquire wait (`acquire`) before the fragment stage reads it.
    void record_first_transition(VkCommandBuffer command_buffer) const {
        if (layout_ready_) {
            return;
        }
        VkImageMemoryBarrier2 barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
        barrier.srcStageMask = VK_PIPELINE_STAGE_NONE;
        barrier.srcAccessMask = 0;
        barrier.dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        barrier.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
        barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        barrier.image = image_;
        barrier.subresourceRange.aspectMask =
            desc_.format == rhi::ExternalTextureFormat::Nv12
                ? static_cast<VkImageAspectFlags>(VK_IMAGE_ASPECT_PLANE_0_BIT |
                                                  VK_IMAGE_ASPECT_PLANE_1_BIT)
                : static_cast<VkImageAspectFlags>(VK_IMAGE_ASPECT_COLOR_BIT);
        barrier.subresourceRange.levelCount = 1;
        barrier.subresourceRange.layerCount = 1;
        VkDependencyInfo dependency{};
        dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        dependency.imageMemoryBarrierCount = 1;
        dependency.pImageMemoryBarriers = &barrier;
        vkCmdPipelineBarrier2(command_buffer, &dependency);
        layout_ready_ = true;
    }

private:
    VulkanDevice& owner_;
    std::uint32_t epoch_ = 0;
    VkDevice device_ = VK_NULL_HANDLE;
    rhi::ExternalTextureDesc desc_;
    VkImage image_ = VK_NULL_HANDLE;
    VkDeviceMemory memory_ = VK_NULL_HANDLE;
    std::array<VkImageView, 2> views_{};
    VkSampler sampler_ = VK_NULL_HANDLE;
    VkDescriptorSet descriptor_set_ = VK_NULL_HANDLE;
    VkDescriptorPool descriptor_pool_ = VK_NULL_HANDLE;
    VkSemaphore fence_ = VK_NULL_HANDLE;
    mutable bool layout_ready_ = false;
    std::uint64_t last_acquired_ = 0;
    bool acquired_ = false;
};

} // namespace
#endif // _WIN32

std::expected<std::unique_ptr<rhi::ExternalTexture>, rhi::ExternalTextureError>
VulkanDevice::import_external_texture(const rhi::ExternalTextureDesc& desc) {
#if defined(_WIN32)
    if (!rhi::valid_external_texture_desc(desc)) {
        return std::unexpected(rhi::ExternalTextureError::InvalidArgument);
    }
    if (desc.usage != rhi::ExternalTextureUsage::Sampled) {
        return std::unexpected(rhi::ExternalTextureError::SampledOnly);
    }
    if (status_ == rhi::DeviceStatus::Lost) {
        return std::unexpected(rhi::ExternalTextureError::DeviceLost);
    }
    if (!external_caps_.d3d11_texture ||
        desc.handle_type != rhi::ExternalHandleType::D3D11Texture ||
        !format_supported(external_caps_, desc.format)) {
        return std::unexpected(rhi::ExternalTextureError::Unsupported);
    }
    if (desc.fence_type != rhi::ExternalFenceType::None && !external_caps_.fence_sync) {
        return std::unexpected(rhi::ExternalTextureError::Unsupported);
    }
    const VkFormat format = external_vk_format(desc.format);

    VkExternalMemoryImageCreateInfo external_info{};
    external_info.sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO;
    external_info.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_BIT;
    VkImageCreateInfo image_info{};
    image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image_info.pNext = &external_info;
    image_info.imageType = VK_IMAGE_TYPE_2D;
    image_info.format = format;
    image_info.extent = {desc.extent.width, desc.extent.height, 1};
    image_info.mipLevels = 1;
    image_info.arrayLayers = 1;
    image_info.samples = VK_SAMPLE_COUNT_1_BIT;
    image_info.tiling = VK_IMAGE_TILING_OPTIMAL;
    image_info.usage = VK_IMAGE_USAGE_SAMPLED_BIT;
    image_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    image_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkImage image = VK_NULL_HANDLE;
    if (vkCreateImage(device_, &image_info, nullptr, &image) != VK_SUCCESS) {
        return std::unexpected(rhi::ExternalTextureError::Backend);
    }
    ScopeGuard image_guard([&] { vkDestroyImage(device_, image, nullptr); });

    VkMemoryRequirements requirements{};
    vkGetImageMemoryRequirements(device_, image, &requirements);
    const HANDLE handle = reinterpret_cast<HANDLE>(static_cast<std::uintptr_t>(desc.handle));
    VkMemoryWin32HandlePropertiesKHR handle_properties{};
    handle_properties.sType = VK_STRUCTURE_TYPE_MEMORY_WIN32_HANDLE_PROPERTIES_KHR;
    if (vkGetMemoryWin32HandlePropertiesKHR(device_,
                                            VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_BIT,
                                            handle, &handle_properties) != VK_SUCCESS) {
        return std::unexpected(rhi::ExternalTextureError::Backend);
    }
    const std::uint32_t compatible = requirements.memoryTypeBits & handle_properties.memoryTypeBits;
    if (compatible == 0) {
        return std::unexpected(rhi::ExternalTextureError::Backend);
    }
    VkPhysicalDeviceMemoryProperties memory_properties{};
    vkGetPhysicalDeviceMemoryProperties(physical_device_, &memory_properties);
    std::uint32_t memory_type = UINT32_MAX;
    for (std::uint32_t index = 0; index < memory_properties.memoryTypeCount; ++index) {
        if ((compatible & (1u << index)) != 0) {
            memory_type = index;
            break;
        }
    }
    if (memory_type == UINT32_MAX) {
        return std::unexpected(rhi::ExternalTextureError::Backend);
    }

    VkMemoryDedicatedAllocateInfo dedicated{};
    dedicated.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO;
    dedicated.image = image;
    VkImportMemoryWin32HandleInfoKHR import_memory{};
    import_memory.sType = VK_STRUCTURE_TYPE_IMPORT_MEMORY_WIN32_HANDLE_INFO_KHR;
    import_memory.pNext = &dedicated;
    import_memory.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_BIT;
    import_memory.handle = handle;
    VkMemoryAllocateInfo allocation{};
    allocation.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocation.pNext = &import_memory;
    allocation.allocationSize = requirements.size;
    allocation.memoryTypeIndex = memory_type;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    if (vkAllocateMemory(device_, &allocation, nullptr, &memory) != VK_SUCCESS) {
        return std::unexpected(rhi::ExternalTextureError::Backend);
    }
    ScopeGuard memory_guard([&] { vkFreeMemory(device_, memory, nullptr); });
    if (vkBindImageMemory(device_, image, memory, 0) != VK_SUCCESS) {
        return std::unexpected(rhi::ExternalTextureError::Backend);
    }

    std::array<VkImageView, 2> views{};
    const auto create_view = [&](VkFormat view_format, VkImageAspectFlags aspect) -> VkImageView {
        VkImageViewCreateInfo view_info{};
        view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view_info.image = image;
        view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view_info.format = view_format;
        view_info.subresourceRange.aspectMask = aspect;
        view_info.subresourceRange.levelCount = 1;
        view_info.subresourceRange.layerCount = 1;
        VkImageView view = VK_NULL_HANDLE;
        check_vk(vkCreateImageView(device_, &view_info, nullptr, &view),
                 "vkCreateImageView(external)");
        return view;
    };
    const auto destroy_views = [&] {
        for (const VkImageView view : views) {
            if (view != VK_NULL_HANDLE) {
                vkDestroyImageView(device_, view, nullptr);
            }
        }
    };
    try {
        if (desc.format == rhi::ExternalTextureFormat::Nv12) {
            views[0] = create_view(VK_FORMAT_R8_UNORM, VK_IMAGE_ASPECT_PLANE_0_BIT);
            views[1] = create_view(VK_FORMAT_R8G8_UNORM, VK_IMAGE_ASPECT_PLANE_1_BIT);
        } else {
            views[0] = create_view(format, VK_IMAGE_ASPECT_COLOR_BIT);
        }
    } catch (...) {
        destroy_views();
        return std::unexpected(rhi::ExternalTextureError::Backend);
    }
    ScopeGuard views_guard(destroy_views);

    VkSamplerCreateInfo sampler_info{};
    sampler_info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sampler_info.magFilter = VK_FILTER_LINEAR;
    sampler_info.minFilter = VK_FILTER_LINEAR;
    sampler_info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sampler_info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler_info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler_info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler_info.maxLod = 0.0f;
    VkSampler sampler = VK_NULL_HANDLE;
    if (vkCreateSampler(device_, &sampler_info, nullptr, &sampler) != VK_SUCCESS) {
        return std::unexpected(rhi::ExternalTextureError::Backend);
    }
    ScopeGuard sampler_guard([&] { vkDestroySampler(device_, sampler, nullptr); });

    // The single-plane bind set. NV12 would need a two-binding layout and the Y/UV shader, which
    // this slice does not have (`nv12_sampling` is false); the import still succeeds so the handle
    // is validated and the remaining work is a pipeline, not a new seam.
    VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
    VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
    ScopeGuard set_guard([&] {
        if (descriptor_set != VK_NULL_HANDLE) {
            vkFreeDescriptorSets(device_, descriptor_pool, 1, &descriptor_set);
        }
    });
    if (desc.format != rhi::ExternalTextureFormat::Nv12) {
        descriptor_set = allocate_descriptor_set("import_external_texture", descriptor_pool);
        VkDescriptorImageInfo image_descriptor{};
        image_descriptor.sampler = sampler;
        image_descriptor.imageView = views[0];
        image_descriptor.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = descriptor_set;
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &image_descriptor;
        vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);
    }

    // The producer's shared timeline fence (VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_D3D12_FENCE_BIT).
    VkSemaphore fence = VK_NULL_HANDLE;
    ScopeGuard fence_guard([&] {
        if (fence != VK_NULL_HANDLE) {
            vkDestroySemaphore(device_, fence, nullptr);
        }
    });
    if (desc.fence_type == rhi::ExternalFenceType::D3D12Fence) {
        VkSemaphoreTypeCreateInfo type_info{};
        type_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO;
        type_info.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
        type_info.initialValue = 0;
        VkSemaphoreCreateInfo semaphore_info{};
        semaphore_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        semaphore_info.pNext = &type_info;
        if (vkCreateSemaphore(device_, &semaphore_info, nullptr, &fence) != VK_SUCCESS) {
            return std::unexpected(rhi::ExternalTextureError::Backend);
        }
        VkImportSemaphoreWin32HandleInfoKHR import_semaphore{};
        import_semaphore.sType = VK_STRUCTURE_TYPE_IMPORT_SEMAPHORE_WIN32_HANDLE_INFO_KHR;
        import_semaphore.semaphore = fence;
        import_semaphore.handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_D3D12_FENCE_BIT;
        import_semaphore.handle =
            reinterpret_cast<HANDLE>(static_cast<std::uintptr_t>(desc.fence_handle));
        if (vkImportSemaphoreWin32HandleKHR(device_, &import_semaphore) != VK_SUCCESS) {
            return std::unexpected(rhi::ExternalTextureError::Backend);
        }
    }

    resource_created();
    ScopeGuard live_guard([&] { resource_destroyed(); });
    auto texture =
        std::make_unique<VulkanExternalTexture>(*this, epoch_, device_, desc, image, memory, views,
                                                sampler, descriptor_set, descriptor_pool, fence);
    live_guard.dismiss();
    image_guard.dismiss();
    memory_guard.dismiss();
    views_guard.dismiss();
    sampler_guard.dismiss();
    set_guard.dismiss();
    fence_guard.dismiss();
    return texture;
#else
    (void)desc;
    return std::unexpected(rhi::ExternalTextureError::Unsupported);
#endif
}

void VulkanCommandList::bind_external_texture(std::uint32_t slot,
                                              const rhi::ExternalTexture& texture) {
#if defined(_WIN32)
    require_usable("bind_external_texture");
    if (current_layout_ == VK_NULL_HANDLE) {
        throw std::runtime_error("bind_external_texture: missing pipeline");
    }
    if (slot != 0) {
        throw std::invalid_argument(
            "bind_external_texture: the layout declares the sampled image at slot 0 only");
    }
    const auto& external = vulkan_cast<const VulkanExternalTexture>(texture);
    if (external.format() == rhi::ExternalTextureFormat::Nv12) {
        throw std::runtime_error("bind_external_texture: NV12 sampling needs the Y/UV conversion "
                                 "pipeline (ExternalTextureCaps::nv12_sampling is false)");
    }
    const VkDescriptorSet descriptor_set = external.descriptor_set();
    if (descriptor_set == VK_NULL_HANDLE) {
        throw std::runtime_error("bind_external_texture: the import has no descriptor set");
    }
    external.record_first_transition(buffer_);
    vkCmdBindDescriptorSets(buffer_, VK_PIPELINE_BIND_POINT_GRAPHICS, current_layout_, slot, 1,
                            &descriptor_set, 0, nullptr);
    // The external texture occupies the sampled slot, so a render pass on a target that was bound
    // there is legal again, like bind_texture.
    sampled_target_ = nullptr;
#else
    (void)slot;
    (void)texture;
    throw std::runtime_error("bind_external_texture: this build has no external texture interop");
#endif
}

} // namespace tessera::rendering::vulkan
