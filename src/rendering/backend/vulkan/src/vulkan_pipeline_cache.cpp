// SPDX-License-Identifier: MIT
//
// Vulkan pipeline cache blob (RHI 1.30, ADR-144, issue #1860). The driver owns the payload format;
// this file wraps it with the shared device-identity envelope, creates the VkPipelineCache from a
// persisted blob and serializes it back.

#include "pipeline_cache_blob.hpp"
#include "vulkan_internal.hpp"

#include <cstring>
#include <utility>

namespace tessera::rendering::vulkan {
namespace {

// A serialized driver pipeline cache is a few megabytes in practice; this ceiling keeps a corrupt
// size query from allocating without bound. The CacheStore kind budget is the normal limit.
constexpr std::size_t kMaxPipelineCacheBytes = 64U * 1024U * 1024U;
constexpr std::size_t kUuidBytes = 16;

} // namespace

void VulkanDevice::create_pipeline_cache() {
    if (device_ == VK_NULL_HANDLE) {
        return;
    }
    VkPipelineCacheCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
    // An optional device feature: if the driver refuses an empty cache, pipelines are still
    // created with VK_NULL_HANDLE and no blob is produced.
    if (vkCreatePipelineCache(device_, &info, nullptr, &pipeline_cache_) != VK_SUCCESS) {
        pipeline_cache_ = VK_NULL_HANDLE;
    }
}

rhi::DeviceIdentity VulkanDevice::device_identity() const {
    rhi::DeviceIdentity identity;
    identity.backend = rhi::Backend::Vulkan;
    identity.rhi_version = rhi::kRhiVersion;
    if (physical_device_ == VK_NULL_HANDLE || device_ == VK_NULL_HANDLE) {
        return identity;
    }
    VkPhysicalDeviceIDProperties ids{};
    ids.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES;
    VkPhysicalDeviceDriverProperties driver{};
    driver.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES;
    driver.pNext = &ids;
    VkPhysicalDeviceProperties2 properties{};
    properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    properties.pNext = &driver;
    vkGetPhysicalDeviceProperties2(physical_device_, &properties);
    std::memcpy(identity.device_uuid.data(), ids.deviceUUID, kUuidBytes);
    std::memcpy(identity.driver_uuid.data(), ids.driverUUID, kUuidBytes);
    identity.driver_id = static_cast<std::uint32_t>(driver.driverID);
    identity.driver_version = properties.properties.driverVersion;
    identity.vendor_id = properties.properties.vendorID;
    identity.device_id = properties.properties.deviceID;
    return identity;
}

bool VulkanDevice::load_pipeline_cache(std::span<const std::uint8_t> data) {
    if (device_ == VK_NULL_HANDLE || status_ != rhi::DeviceStatus::Ready) {
        return false;
    }
    rhi_detail::PipelineCacheBlobView view;
    if (!rhi_detail::decode_pipeline_cache_blob(data, device_identity(), view)) {
        return false;
    }
    // VkPipelineCacheCreateInfo requires initialDataSize to be a multiple of 4; a payload that is
    // not is corrupt or from another producer and is dropped here instead of reaching validation.
    if (view.payload.size() % 4U != 0U) {
        return false;
    }
    VkPipelineCache previous = pipeline_cache_;
    pipeline_cache_ = VK_NULL_HANDLE;
    if (previous != VK_NULL_HANDLE) {
        vkDestroyPipelineCache(device_, previous, nullptr);
    }
    VkPipelineCacheCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
    info.initialDataSize = view.payload.size();
    info.pInitialData = view.payload.empty() ? nullptr : view.payload.data();
    // A driver that rejects the blob leaves no cache; recreate an empty one so later pipelines
    // still populate a cache for the next launch.
    if (vkCreatePipelineCache(device_, &info, nullptr, &pipeline_cache_) != VK_SUCCESS) {
        pipeline_cache_ = VK_NULL_HANDLE;
        create_pipeline_cache();
        return false;
    }
    return true;
}

std::vector<std::uint8_t> VulkanDevice::pipeline_cache_data() const {
    if (device_ == VK_NULL_HANDLE || status_ != rhi::DeviceStatus::Ready ||
        pipeline_cache_ == VK_NULL_HANDLE) {
        return {};
    }
    std::size_t size = 0;
    if (vkGetPipelineCacheData(device_, pipeline_cache_, &size, nullptr) != VK_SUCCESS ||
        size == 0 || size > kMaxPipelineCacheBytes) {
        return {};
    }
    std::vector<std::uint8_t> payload(size);
    for (int attempt = 0; attempt < 3; ++attempt) {
        std::size_t written = payload.size();
        const VkResult result =
            vkGetPipelineCacheData(device_, pipeline_cache_, &written, payload.data());
        if (result == VK_SUCCESS) {
            payload.resize(written);
            if (payload.empty()) {
                return {};
            }
            return rhi_detail::encode_pipeline_cache_blob(device_identity(), payload);
        }
        if (result != VK_INCOMPLETE) {
            return {};
        }
        // The driver's cache grew between the size query and the copy: query again, bounded.
        written = 0;
        if (vkGetPipelineCacheData(device_, pipeline_cache_, &written, nullptr) != VK_SUCCESS ||
            written == 0 || written > kMaxPipelineCacheBytes) {
            return {};
        }
        payload.resize(written);
    }
    return {};
}

} // namespace tessera::rendering::vulkan
