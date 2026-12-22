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

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <memory>
#include <optional>
#include <span>
#include <utility>

namespace tessera::rendering::vulkan {
namespace {

// The formats a producer's texture maps to. A two-plane 4:2:0 picture is one multi-planar image,
// whose planes are viewed in their own formats, or one image per plane in the split form. P010 is
// read as plain 16-bit samples in both, so one conversion serves them.
struct ExternalFormats {
    VkFormat whole = VK_FORMAT_UNDEFINED;
    VkFormat luma = VK_FORMAT_UNDEFINED;
    VkFormat chroma = VK_FORMAT_UNDEFINED;
};

[[nodiscard]] ExternalFormats external_formats(rhi::ExternalTextureFormat format) {
    switch (format) {
    case rhi::ExternalTextureFormat::Bgra8Unorm:
        return {.whole = VK_FORMAT_B8G8R8A8_UNORM};
    case rhi::ExternalTextureFormat::Rgba8Unorm:
        return {.whole = VK_FORMAT_R8G8B8A8_UNORM};
    case rhi::ExternalTextureFormat::Nv12:
        return {VK_FORMAT_G8_B8R8_2PLANE_420_UNORM, VK_FORMAT_R8_UNORM, VK_FORMAT_R8G8_UNORM};
    case rhi::ExternalTextureFormat::P010:
        return {VK_FORMAT_G10X6_B10X6R10X6_2PLANE_420_UNORM_3PACK16, VK_FORMAT_R16_UNORM,
                VK_FORMAT_R16G16_UNORM};
    }
    return {};
}

// The image an import creates. `planar` images are viewed plane by plane, which needs a
// mutable-format image.
[[nodiscard]] VkImageCreateInfo external_image_info(VkFormat format, bool planar) {
    VkImageCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    info.flags = planar ? static_cast<VkImageCreateFlags>(VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT) : 0U;
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = format;
    info.mipLevels = 1;
    info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = VK_IMAGE_USAGE_SAMPLED_BIT;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    return info;
}

// Whether this driver lays out the planes of a multi-planar image as Direct3D does. No
// specification says so and no query tells: on NVIDIA the driver calls the import supported, reads
// scrambled planes and loses the device when it samples past the memory. So only drivers that were
// tried are named, and the others take the split form, whose single-plane images do agree.
[[nodiscard]] bool shares_plane_layout(VkPhysicalDevice physical_device) {
    VkPhysicalDeviceDriverProperties driver{};
    driver.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES;
    VkPhysicalDeviceProperties2 properties{};
    properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    properties.pNext = &driver;
    vkGetPhysicalDeviceProperties2(physical_device, &properties);
    return driver.driverID == VK_DRIVER_ID_AMD_PROPRIETARY ||
           driver.driverID == VK_DRIVER_ID_AMD_OPEN_SOURCE;
}

// The largest image of `format` the driver can import from a D3D11 handle and sample; nullopt when
// it cannot import one at all.
[[nodiscard]] std::optional<VkExtent3D> importable_extent(VkPhysicalDevice physical_device,
                                                          VkFormat format, bool planar) {
    const VkImageCreateInfo image = external_image_info(format, planar);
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

// True when the plane views of `formats` can be sampled with linear filtering.
[[nodiscard]] bool planes_filterable(VkPhysicalDevice physical_device,
                                     const ExternalFormats& formats) {
    for (const VkFormat format : {formats.luma, formats.chroma}) {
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
    const auto importable = [&](VkFormat format, bool planar) {
        return importable_extent(physical_device_, format, planar).has_value();
    };
    const auto color = [&](rhi::ExternalTextureFormat format) {
        return importable(external_formats(format).whole, false);
    };
    external_caps_.bgra8 = color(rhi::ExternalTextureFormat::Bgra8Unorm);
    external_caps_.rgba8 = color(rhi::ExternalTextureFormat::Rgba8Unorm);
    const bool planar = shares_plane_layout(physical_device_);
    const auto probe_yuv = [&](rhi::ExternalTextureFormat format, bool& joint, bool& split) {
        const ExternalFormats formats = external_formats(format);
        const bool filterable = planes_filterable(physical_device_, formats);
        joint = planar && filterable && importable(formats.whole, true);
        split = filterable && importable(formats.luma, false) && importable(formats.chroma, false);
        return joint || split;
    };
    const bool nv12 =
        probe_yuv(rhi::ExternalTextureFormat::Nv12, external_caps_.nv12, external_caps_.nv12_split);
    const bool p010 =
        probe_yuv(rhi::ExternalTextureFormat::P010, external_caps_.p010, external_caps_.p010_split);
    external_caps_.nv12_sampling = nv12 || p010;
    external_caps_.d3d11_texture =
        external_caps_.bgra8 || external_caps_.rgba8 || external_caps_.nv12_sampling;
    external_caps_.fence_sync = external_semaphore_win32_enabled_;
    external_caps_.adapter_luid = adapter_luid(physical_device_);
}

#if defined(_WIN32)
namespace {

[[nodiscard]] HANDLE to_handle(std::uint64_t value) {
    return reinterpret_cast<HANDLE>(static_cast<std::uintptr_t>(value));
}

// Creates image `index` of the import over the producer's memory. Throws on a rejected handle;
// `out` owns whatever was created by then.
void import_image(VkDevice device, std::uint64_t handle, const VkImageCreateInfo& info,
                  VulkanExternalImage& out, std::size_t index) {
    VkExternalMemoryImageCreateInfo external_info{};
    external_info.sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO;
    external_info.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_BIT;
    VkImageCreateInfo image_info = info;
    image_info.pNext = &external_info;
    check_vk(vkCreateImage(device, &image_info, nullptr, &out.images[index]),
             "vkCreateImage(external)");
    const VkImage image = out.images[index];

    VkMemoryRequirements requirements{};
    vkGetImageMemoryRequirements(device, image, &requirements);
    VkMemoryWin32HandlePropertiesKHR handle_properties{};
    handle_properties.sType = VK_STRUCTURE_TYPE_MEMORY_WIN32_HANDLE_PROPERTIES_KHR;
    check_vk(vkGetMemoryWin32HandlePropertiesKHR(device,
                                                 VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_BIT,
                                                 to_handle(handle), &handle_properties),
             "vkGetMemoryWin32HandlePropertiesKHR");
    const std::uint32_t compatible = requirements.memoryTypeBits & handle_properties.memoryTypeBits;
    if (compatible == 0) {
        check_vk(VK_ERROR_INVALID_EXTERNAL_HANDLE, "external texture memory type");
    }

    VkMemoryDedicatedAllocateInfo dedicated{};
    dedicated.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO;
    dedicated.image = image;
    VkImportMemoryWin32HandleInfoKHR import_memory{};
    import_memory.sType = VK_STRUCTURE_TYPE_IMPORT_MEMORY_WIN32_HANDLE_INFO_KHR;
    import_memory.pNext = &dedicated;
    import_memory.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_BIT;
    import_memory.handle = to_handle(handle);
    VkMemoryAllocateInfo allocation{};
    allocation.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocation.pNext = &import_memory;
    allocation.allocationSize = requirements.size;
    allocation.memoryTypeIndex = static_cast<std::uint32_t>(std::countr_zero(compatible));
    check_vk(vkAllocateMemory(device, &allocation, nullptr, &out.memories[index]),
             "vkAllocateMemory(external)");
    check_vk(vkBindImageMemory(device, image, out.memories[index], 0),
             "vkBindImageMemory(external)");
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
        !external_caps_.imports(desc.format, desc.chroma_handle != 0) ||
        (desc.fence_type != rhi::ExternalFenceType::None && !external_caps_.fence_sync)) {
        return std::unexpected(rhi::ExternalTextureError::Unsupported);
    }
    // The images of this import: one, or the luma and the chroma texture of the split form.
    struct Source {
        std::uint64_t handle = 0;
        VkImageCreateInfo info{};
    };
    const ExternalFormats formats = external_formats(desc.format);
    const bool yuv = rhi::is_yuv_format(desc.format);
    const bool split = desc.chroma_handle != 0;
    std::array<Source, 2> sources{
        Source{desc.handle,
               external_image_info(split ? formats.luma : formats.whole, yuv && !split)},
        Source{desc.chroma_handle, external_image_info(formats.chroma, false)}};
    sources[0].info.extent = {desc.extent.width, desc.extent.height, 1};
    sources[1].info.extent = {desc.extent.width / 2, desc.extent.height / 2, 1};
    const std::span<const Source> used = std::span(sources).first(split ? 2 : 1);
    for (const Source& source : used) {
        const std::optional<VkExtent3D> limit =
            importable_extent(physical_device_, source.info.format, source.info.flags != 0);
        if (!limit || source.info.extent.width > limit->width ||
            source.info.extent.height > limit->height) {
            return std::unexpected(rhi::ExternalTextureError::Unsupported);
        }
    }
    try {
        // The shared bundle releases whatever a failing step left behind.
        auto image = std::make_shared<VulkanExternalImage>(*this, epoch_);
        for (std::size_t index = 0; index < used.size(); ++index) {
            import_image(device_, used[index].handle, used[index].info, *image, index);
        }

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

        const auto plane = [split](VkImageAspectFlagBits aspect) {
            return static_cast<VkImageAspectFlags>(split ? VK_IMAGE_ASPECT_COLOR_BIT : aspect);
        };
        image->views[0] =
            yuv ? create_view(device_, image->images[0], formats.luma,
                              plane(VK_IMAGE_ASPECT_PLANE_0_BIT))
                : create_view(device_, image->images[0], formats.whole, VK_IMAGE_ASPECT_COLOR_BIT);
        image->sets[0] = allocate_descriptor_set("import_external_texture", image->pools[0]);
        write_sampled_set(device_, image->sets[0], image->sampler, image->views[0]);
        // An import may be allowed where sampling is not; it then has no chroma set to bind and no
        // pipeline can be created to draw it.
        if (yuv && external_texture_caps().nv12_sampling) {
            image->views[1] = create_view(device_, image->images[split ? 1 : 0], formats.chroma,
                                          plane(VK_IMAGE_ASPECT_PLANE_1_BIT));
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
