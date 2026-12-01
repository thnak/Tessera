// SPDX-License-Identifier: MIT
//
// Oversized swapchain (VK_KHR_swapchain_maintenance1, with VK_KHR_surface_maintenance1 for the
// capability query). While a window is being resized the compositor shows the last presented image
// at its old size and fills the rest of the window with its background: a black strip at the
// growing edge, filled in steps as new swapchains arrive. With ONE_TO_ONE present scaling and MIN
// gravity the images may be larger than the window and are shown 1:1 from its top-left corner, so
// images with headroom cover a growing window, and a resize inside them creates no swapchain.
//
// Everything here is optional: a driver, header or instance without the extensions takes the path
// that existed before, with images exactly the window's size.

#pragma once

#include "vulkan_internal.hpp"

#include <cstdint>
#include <cstring>
#include <vector>

namespace tessera::rendering::vulkan {

// Image extent for an oversized swapchain over a window of `window`: half again per axis, rounded
// up to 128, never below the floor (so a small window can grow a long way before the first
// recreate) and never above `max_dimension` or below the window itself. A window that stays inside
// it needs no new swapchain, which is the point: growing and shrinking a window does not create
// swapchains.
[[nodiscard]] constexpr std::uint32_t oversized_axis(std::uint32_t window,
                                                     std::uint32_t floor_value,
                                                     std::uint32_t max_dimension) noexcept {
    std::uint64_t grown = static_cast<std::uint64_t>(window) + window / 2U;
    grown = grown < floor_value ? floor_value : grown;
    grown = (grown + 127U) / 128U * 128U;
    if (grown > max_dimension) {
        grown = max_dimension;
    }
    return static_cast<std::uint32_t>(grown < window ? window : grown);
}

// The floor of an oversized image: a window up to full HD never outgrows it.
inline constexpr std::uint32_t kOversizedFloorWidth = 1920;
inline constexpr std::uint32_t kOversizedFloorHeight = 1080;
inline constexpr std::uint32_t kOversizedLimit = 16384;

// True when images of `image` are still a sensible home for `window`: they cover it, and are not
// more than twice what a fresh swapchain for that window would be per axis. Judged against the
// fresh size (floor included), so a small window on floor-sized images is never "wasteful" and a
// recreation cannot immediately ask for another one.
[[nodiscard]] constexpr bool oversized_covers(std::uint32_t image_width, std::uint32_t image_height,
                                              std::uint32_t window_width,
                                              std::uint32_t window_height) noexcept {
    if (window_width > image_width || window_height > image_height) {
        return false;
    }
    return image_width <=
               2U * oversized_axis(window_width, kOversizedFloorWidth, kOversizedLimit) &&
           image_height <=
               2U * oversized_axis(window_height, kOversizedFloorHeight, kOversizedLimit);
}

#if defined(VK_KHR_swapchain_maintenance1) && defined(VK_KHR_surface_maintenance1) &&              \
    defined(VK_KHR_get_surface_capabilities2)
#define TESSERA_VULKAN_HAS_PRESENT_SCALING 1

[[nodiscard]] inline bool instance_has_extension(const char* name) {
    std::uint32_t count = 0;
    if (vkEnumerateInstanceExtensionProperties(nullptr, &count, nullptr) != VK_SUCCESS) {
        return false;
    }
    std::vector<VkExtensionProperties> all(count);
    if (vkEnumerateInstanceExtensionProperties(nullptr, &count, all.data()) != VK_SUCCESS) {
        return false;
    }
    for (const VkExtensionProperties& ext : all) {
        if (std::strcmp(ext.extensionName, name) == 0) {
            return true;
        }
    }
    return false;
}

// Adds the instance extensions VK_KHR_swapchain_maintenance1 needs, when both exist.
[[nodiscard]] inline bool
add_surface_maintenance1_instance_extensions(std::vector<const char*>& extensions) {
    const bool has_caps2 = instance_has_extension(VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME);
    const bool has_maint = instance_has_extension(VK_KHR_SURFACE_MAINTENANCE_1_EXTENSION_NAME);
    if (!has_caps2 || !has_maint) {
        return false;
    }
    extensions.push_back(VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME);
    extensions.push_back(VK_KHR_SURFACE_MAINTENANCE_1_EXTENSION_NAME);
    return true;
}

// Enables VK_KHR_swapchain_maintenance1 on a device being created when the driver offers the
// extension and reports the feature: adds the extension name and chains the enabled feature in
// front of `enabled_2`'s chain (`enabled` must outlive vkCreateDevice).
[[nodiscard]] inline bool enable_swapchain_maintenance1(
    VkPhysicalDevice physical_device, VkPhysicalDeviceSwapchainMaintenance1FeaturesKHR& enabled,
    VkPhysicalDeviceFeatures2& enabled_2, std::vector<const char*>& device_extensions) {
    std::uint32_t count = 0;
    if (vkEnumerateDeviceExtensionProperties(physical_device, nullptr, &count, nullptr) !=
        VK_SUCCESS) {
        return false;
    }
    std::vector<VkExtensionProperties> all(count);
    if (vkEnumerateDeviceExtensionProperties(physical_device, nullptr, &count, all.data()) !=
        VK_SUCCESS) {
        return false;
    }
    bool offered = false;
    for (const VkExtensionProperties& ext : all) {
        offered = offered || std::strcmp(ext.extensionName,
                                         VK_KHR_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME) == 0;
    }
    if (!offered) {
        return false;
    }
    VkPhysicalDeviceSwapchainMaintenance1FeaturesKHR supported{};
    supported.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SWAPCHAIN_MAINTENANCE_1_FEATURES_KHR;
    VkPhysicalDeviceFeatures2 query{};
    query.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    query.pNext = &supported;
    vkGetPhysicalDeviceFeatures2(physical_device, &query);
    if (supported.swapchainMaintenance1 != VK_TRUE) {
        return false;
    }
    device_extensions.push_back(VK_KHR_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME);
    enabled.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SWAPCHAIN_MAINTENANCE_1_FEATURES_KHR;
    enabled.swapchainMaintenance1 = VK_TRUE;
    enabled.pNext = enabled_2.pNext;
    enabled_2.pNext = &enabled;
    return true;
}

// True when `present_mode` on `surface` can present an image larger than the window 1:1, anchored
// at the top left (ONE_TO_ONE scaling with MIN gravity on both axes). Asks the driver
// (vkGetPhysicalDeviceSurfaceCapabilities2KHR with the present mode chained), so a surface that
// supports it only for some modes is answered per mode.
[[nodiscard]] inline bool surface_supports_oversized_present(VkPhysicalDevice physical_device,
                                                             VkSurfaceKHR surface,
                                                             VkPresentModeKHR present_mode) {
    if (vkGetPhysicalDeviceSurfaceCapabilities2KHR == nullptr) {
        return false;
    }
    VkSurfacePresentModeKHR mode{};
    mode.sType = VK_STRUCTURE_TYPE_SURFACE_PRESENT_MODE_KHR;
    mode.presentMode = present_mode;
    VkPhysicalDeviceSurfaceInfo2KHR info{};
    info.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SURFACE_INFO_2_KHR;
    info.pNext = &mode;
    info.surface = surface;
    VkSurfacePresentScalingCapabilitiesKHR scaling{};
    scaling.sType = VK_STRUCTURE_TYPE_SURFACE_PRESENT_SCALING_CAPABILITIES_KHR;
    VkSurfaceCapabilities2KHR capabilities{};
    capabilities.sType = VK_STRUCTURE_TYPE_SURFACE_CAPABILITIES_2_KHR;
    capabilities.pNext = &scaling;
    if (vkGetPhysicalDeviceSurfaceCapabilities2KHR(physical_device, &info, &capabilities) !=
        VK_SUCCESS) {
        return false;
    }
    return (scaling.supportedPresentScaling & VK_PRESENT_SCALING_ONE_TO_ONE_BIT_KHR) != 0 &&
           (scaling.supportedPresentGravityX & VK_PRESENT_GRAVITY_MIN_BIT_KHR) != 0 &&
           (scaling.supportedPresentGravityY & VK_PRESENT_GRAVITY_MIN_BIT_KHR) != 0;
}

// The create-info chain element: the image is shown 1:1 from the window's top-left corner.
[[nodiscard]] inline VkSwapchainPresentScalingCreateInfoKHR oversized_present_create_info() {
    VkSwapchainPresentScalingCreateInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_SCALING_CREATE_INFO_KHR;
    info.scalingBehavior = VK_PRESENT_SCALING_ONE_TO_ONE_BIT_KHR;
    info.presentGravityX = VK_PRESENT_GRAVITY_MIN_BIT_KHR;
    info.presentGravityY = VK_PRESENT_GRAVITY_MIN_BIT_KHR;
    return info;
}
#endif

static_assert(oversized_axis(800, 1280, 16384) == 1280, "a small window gets the floor");
static_assert(oversized_axis(1000, 720, 16384) == 1536, "half again, rounded up to 128");
static_assert(oversized_axis(5000, 720, 6000) == 6000, "the device limit caps it");
static_assert(oversized_axis(8200, 720, 8192) == 8200, "never below the window itself");
static_assert(oversized_covers(1536, 1152, 1000, 800), "headroom covers the window");
static_assert(!oversized_covers(1536, 1152, 1600, 800), "an outgrown width is not covered");
static_assert(!oversized_covers(8000, 8000, 400, 400), "a huge image for a tiny window is waste");
static_assert(oversized_covers(1920, 1080, 349, 620),
              "a small window on floor-sized images is fine");

} // namespace tessera::rendering::vulkan
