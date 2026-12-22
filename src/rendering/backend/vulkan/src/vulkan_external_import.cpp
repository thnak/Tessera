// SPDX-License-Identifier: MIT
//
// Importing an external texture into the Vulkan backend (RHI 1.35, issue #1302). On Windows a
// shared D3D11 texture (an NT handle) comes in through VK_KHR_external_memory_win32 and its shared
// timeline fence through VK_KHR_external_semaphore_win32; every other build reports unsupported,
// because the capability must name an interop the device actually enabled. There is no fallback
// copy.

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "vulkan_external_texture.hpp"
#include "vulkan_internal.hpp"

#include <bit>
#include <cstdint>
#include <cstring>
#include <exception>
#include <memory>
#include <optional>
#include <utility>

namespace tessera::rendering::vulkan {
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

// The image an import creates. The plane views of NV12 have their own formats, which needs a
// mutable-format image.
[[nodiscard]] VkImageCreateInfo external_image_info(rhi::ExternalTextureFormat format) {
    VkImageCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    info.flags = format == rhi::ExternalTextureFormat::Nv12
                     ? static_cast<VkImageCreateFlags>(VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT)
                     : 0U;
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = external_vk_format(format);
    info.mipLevels = 1;
    info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = VK_IMAGE_USAGE_SAMPLED_BIT;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    return info;
}

// The largest image of `format` the driver can import from a D3D11 handle and sample; nullopt when
// it cannot import one at all.
[[nodiscard]] std::optional<VkExtent3D> importable_extent(VkPhysicalDevice physical_device,
                                                          rhi::ExternalTextureFormat format) {
    const VkImageCreateInfo image = external_image_info(format);
    VkFormatProperties properties{};
    vkGetPhysicalDeviceFormatProperties(physical_device, image.format, &properties);
    if ((properties.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) == 0) {
        return std::nullopt;
    }
    VkPhysicalDeviceExternalImageFormatInfo external{};
    external.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO;
    external.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_BIT;
    VkPhysicalDeviceImageFormatInfo2 info{};
    info.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2;
    info.pNext = &external;
    info.format = image.format;
    info.type = image.imageType;
    info.tiling = image.tiling;
    info.usage = image.usage;
    info.flags = image.flags;
    VkExternalImageFormatProperties external_properties{};
    external_properties.sType = VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES;
    VkImageFormatProperties2 result{};
    result.sType = VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2;
    result.pNext = &external_properties;
    if (vkGetPhysicalDeviceImageFormatProperties2(physical_device, &info, &result) != VK_SUCCESS ||
        (external_properties.externalMemoryProperties.externalMemoryFeatures &
         VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT) == 0) {
        return std::nullopt;
    }
    return result.imageFormatProperties.maxExtent;
}

// True when the plane view formats can be sampled with linear filtering.
[[nodiscard]] bool plane_formats_filterable(VkPhysicalDevice physical_device) {
    for (const VkFormat format : {VK_FORMAT_R8_UNORM, VK_FORMAT_R8G8_UNORM}) {
        VkFormatProperties properties{};
        vkGetPhysicalDeviceFormatProperties(physical_device, format, &properties);
        if ((properties.optimalTilingFeatures &
             VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) == 0) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] std::uint64_t adapter_luid(VkPhysicalDevice physical_device) {
    VkPhysicalDeviceIDProperties ids{};
    ids.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES;
    VkPhysicalDeviceProperties2 properties{};
    properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    properties.pNext = &ids;
    vkGetPhysicalDeviceProperties2(physical_device, &properties);
    std::uint64_t luid = 0;
    if (ids.deviceLUIDValid == VK_TRUE) {
        static_assert(sizeof(luid) == VK_LUID_SIZE);
        std::memcpy(&luid, ids.deviceLUID, sizeof(luid));
    }
    return luid;
}

} // namespace

void VulkanDevice::probe_external_texture_capabilities() {
    external_caps_ = rhi::ExternalTextureCaps{};
    // Only a Windows build can have enabled the Win32 interop extensions (vulkan_instance.cpp), so
    // every other host answers "nothing" rather than a capability it cannot honour.
    if (physical_device_ == VK_NULL_HANDLE || device_ == VK_NULL_HANDLE ||
        !external_memory_win32_enabled_) {
        return;
    }
    const auto importable = [&](rhi::ExternalTextureFormat format) {
        return importable_extent(physical_device_, format).has_value();
    };
    external_caps_.bgra8 = importable(rhi::ExternalTextureFormat::Bgra8Unorm);
    external_caps_.rgba8 = importable(rhi::ExternalTextureFormat::Rgba8Unorm);
    external_caps_.nv12 = importable(rhi::ExternalTextureFormat::Nv12);
    external_caps_.d3d11_texture =
        external_caps_.bgra8 || external_caps_.rgba8 || external_caps_.nv12;
    external_caps_.nv12_sampling =
        external_caps_.nv12 && plane_formats_filterable(physical_device_);
    external_caps_.fence_sync = external_semaphore_win32_enabled_;
    external_caps_.adapter_luid = adapter_luid(physical_device_);
}

#if defined(_WIN32)
namespace {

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

[[nodiscard]] HANDLE to_handle(std::uint64_t value) {
    return reinterpret_cast<HANDLE>(static_cast<std::uintptr_t>(value));
}

// Creates the image over the producer's memory. Throws on a rejected handle; `out` owns whatever
// was created by then.
void import_image(VkDevice device, const rhi::ExternalTextureDesc& desc, VulkanExternalImage& out) {
    VkExternalMemoryImageCreateInfo external_info{};
    external_info.sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO;
    external_info.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_BIT;
    VkImageCreateInfo image_info = external_image_info(desc.format);
    image_info.pNext = &external_info;
    image_info.extent = {desc.extent.width, desc.extent.height, 1};
    check_vk(vkCreateImage(device, &image_info, nullptr, &out.image), "vkCreateImage(external)");

    VkMemoryRequirements requirements{};
    vkGetImageMemoryRequirements(device, out.image, &requirements);
    VkMemoryWin32HandlePropertiesKHR handle_properties{};
    handle_properties.sType = VK_STRUCTURE_TYPE_MEMORY_WIN32_HANDLE_PROPERTIES_KHR;
    check_vk(vkGetMemoryWin32HandlePropertiesKHR(device,
                                                 VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_BIT,
                                                 to_handle(desc.handle), &handle_properties),
             "vkGetMemoryWin32HandlePropertiesKHR");
    const std::uint32_t compatible = requirements.memoryTypeBits & handle_properties.memoryTypeBits;
    if (compatible == 0) {
        check_vk(VK_ERROR_INVALID_EXTERNAL_HANDLE, "external texture memory type");
    }

    VkMemoryDedicatedAllocateInfo dedicated{};
    dedicated.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO;
    dedicated.image = out.image;
    VkImportMemoryWin32HandleInfoKHR import_memory{};
    import_memory.sType = VK_STRUCTURE_TYPE_IMPORT_MEMORY_WIN32_HANDLE_INFO_KHR;
    import_memory.pNext = &dedicated;
    import_memory.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_BIT;
    import_memory.handle = to_handle(desc.handle);
    VkMemoryAllocateInfo allocation{};
    allocation.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocation.pNext = &import_memory;
    allocation.allocationSize = requirements.size;
    allocation.memoryTypeIndex = static_cast<std::uint32_t>(std::countr_zero(compatible));
    check_vk(vkAllocateMemory(device, &allocation, nullptr, &out.memory),
             "vkAllocateMemory(external)");
    check_vk(vkBindImageMemory(device, out.image, out.memory, 0), "vkBindImageMemory(external)");
}

[[nodiscard]] VkImageView create_view(VkDevice device, VkImage image, VkFormat format,
                                      VkImageAspectFlags aspect) {
    VkImageViewCreateInfo view_info{};
    view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view_info.image = image;
    view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view_info.format = format;
    view_info.subresourceRange.aspectMask = aspect;
    view_info.subresourceRange.levelCount = 1;
    view_info.subresourceRange.layerCount = 1;
    VkImageView view = VK_NULL_HANDLE;
    check_vk(vkCreateImageView(device, &view_info, nullptr, &view), "vkCreateImageView(external)");
    return view;
}

void write_sampled_set(VkDevice device, VkDescriptorSet set, VkSampler sampler, VkImageView view) {
    VkDescriptorImageInfo image{};
    image.sampler = sampler;
    image.imageView = view;
    image.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = set;
    write.dstBinding = 0;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &image;
    vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
}

// The producer's shared ID3D12Fence (an ID3D11Fence shares the same handle type) as a timeline
// semaphore.
void import_fence(VkDevice device, std::uint64_t handle, VulkanExternalImage& out) {
    VkSemaphoreTypeCreateInfo type_info{};
    type_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO;
    type_info.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
    VkSemaphoreCreateInfo semaphore_info{};
    semaphore_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    semaphore_info.pNext = &type_info;
    check_vk(vkCreateSemaphore(device, &semaphore_info, nullptr, &out.fence),
             "vkCreateSemaphore(external)");
    VkImportSemaphoreWin32HandleInfoKHR import_semaphore{};
    import_semaphore.sType = VK_STRUCTURE_TYPE_IMPORT_SEMAPHORE_WIN32_HANDLE_INFO_KHR;
    import_semaphore.semaphore = out.fence;
    import_semaphore.handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_D3D12_FENCE_BIT;
    import_semaphore.handle = to_handle(handle);
    check_vk(vkImportSemaphoreWin32HandleKHR(device, &import_semaphore),
             "vkImportSemaphoreWin32HandleKHR");
}

} // namespace
#endif // _WIN32

std::expected<std::unique_ptr<rhi::ExternalTexture>, rhi::ExternalTextureError>
VulkanDevice::import_external_texture(const rhi::ExternalTextureDesc& desc) {
    if (!rhi::valid_external_texture_desc(desc)) {
        return std::unexpected(rhi::ExternalTextureError::InvalidArgument);
    }
    if (desc.usage != rhi::ExternalTextureUsage::Sampled) {
        return std::unexpected(rhi::ExternalTextureError::SampledOnly);
    }
    if (status_ == rhi::DeviceStatus::Lost) {
        return std::unexpected(rhi::ExternalTextureError::DeviceLost);
    }
#if defined(_WIN32)
    if (desc.handle_type != rhi::ExternalHandleType::D3D11Texture ||
        !format_supported(external_caps_, desc.format) ||
        (desc.fence_type != rhi::ExternalFenceType::None && !external_caps_.fence_sync)) {
        return std::unexpected(rhi::ExternalTextureError::Unsupported);
    }
    const std::optional<VkExtent3D> limit = importable_extent(physical_device_, desc.format);
    if (!limit || desc.extent.width > limit->width || desc.extent.height > limit->height) {
        return std::unexpected(rhi::ExternalTextureError::Unsupported);
    }
    try {
        // The shared bundle releases whatever a failing step left behind.
        auto image = std::make_shared<VulkanExternalImage>(*this, epoch_);
        import_image(device_, desc, *image);

        VkSamplerCreateInfo sampler_info{};
        sampler_info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        sampler_info.magFilter = VK_FILTER_LINEAR;
        sampler_info.minFilter = VK_FILTER_LINEAR;
        sampler_info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        sampler_info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sampler_info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sampler_info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        check_vk(vkCreateSampler(device_, &sampler_info, nullptr, &image->sampler),
                 "vkCreateSampler(external)");

        const bool nv12 = desc.format == rhi::ExternalTextureFormat::Nv12;
        image->views[0] = create_view(
            device_, image->image, nv12 ? VK_FORMAT_R8_UNORM : external_vk_format(desc.format),
            nv12 ? static_cast<VkImageAspectFlags>(VK_IMAGE_ASPECT_PLANE_0_BIT)
                 : static_cast<VkImageAspectFlags>(VK_IMAGE_ASPECT_COLOR_BIT));
        image->sets[0] = allocate_descriptor_set("import_external_texture", image->pools[0]);
        write_sampled_set(device_, image->sets[0], image->sampler, image->views[0]);
        // An import may be allowed where sampling is not; it then has no chroma set to bind and no
        // pipeline can be created to draw it.
        if (nv12 && external_texture_caps().nv12_sampling) {
            image->views[1] = create_view(device_, image->image, VK_FORMAT_R8G8_UNORM,
                                          VK_IMAGE_ASPECT_PLANE_1_BIT);
            image->sets[1] = allocate_descriptor_set_for_layout(
                "import_external_texture(chroma)", second_sampled_layout_, image->pools[1]);
            write_sampled_set(device_, image->sets[1], image->sampler, image->views[1]);
        }
        if (desc.fence_type == rhi::ExternalFenceType::D3D12Fence) {
            import_fence(device_, desc.fence_handle, *image);
        }
        auto texture = std::make_unique<VulkanExternalTexture>(desc, std::move(image));
        resource_created();
        return texture;
    } catch (const std::exception&) {
        return std::unexpected(rhi::ExternalTextureError::Backend);
    }
#else
    return std::unexpected(rhi::ExternalTextureError::Unsupported);
#endif
}

} // namespace tessera::rendering::vulkan
