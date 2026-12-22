// SPDX-License-Identifier: MIT
//
// An imported external texture on Vulkan (RHI 1.35/1.37, issue #1302): the shared handle bundle a
// command list keeps alive until the GPU is done with it, and the RHI object that carries the
// pending fence edges. Only a Windows build can create one (vulkan_external_import.cpp); the types
// are platform-neutral so the command list needs no conditional code.

#pragma once

#include "tessera/rendering/rhi/external_fence_edges.hpp"
#include "tessera/rendering/rhi/external_texture.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <utility>
#include <volk.h>

namespace tessera::rendering::vulkan {

class VulkanDevice;

// The Vulkan objects of one import. A command list that uses the texture shares ownership with its
// submission (CommandResources::externals), so dropping the RHI object never destroys an image the
// GPU still samples. The destructor skips handles that died with a lost device.
struct VulkanExternalImage {
    VulkanExternalImage(VulkanDevice& device_owner, std::uint32_t generation)
        : owner(device_owner),
          epoch(generation) {}
    ~VulkanExternalImage();
    VulkanExternalImage(const VulkanExternalImage&) = delete;
    VulkanExternalImage& operator=(const VulkanExternalImage&) = delete;

    VulkanDevice& owner;
    std::uint32_t epoch = 0;
    // One image, or the luma and chroma textures of a picture shared in the split form.
    std::array<VkImage, 2> images{};
    std::array<VkDeviceMemory, 2> memories{};
    // The colour view, or the luma (R8, R16) and chroma (R8G8, R16G16) views of an NV12 or P010
    // picture.
    std::array<VkImageView, 2> views{};
    // Set 0 (primary sampled image) and, for NV12 and P010, set kSecondSampledSet.
    std::array<VkDescriptorSet, 2> sets{};
    std::array<VkDescriptorPool, 2> pools{};
    VkSampler sampler = VK_NULL_HANDLE;
    VkSemaphore fence = VK_NULL_HANDLE; // the producer's timeline fence, null without one
};

class VulkanExternalTexture final : public rhi::ExternalTexture {
public:
    VulkanExternalTexture(rhi::ExternalTextureDesc desc, std::shared_ptr<VulkanExternalImage> image)
        : desc_(desc),
          image_(std::move(image)) {}
    ~VulkanExternalTexture() override;

    [[nodiscard]] rhi::Extent2D extent() const override {
        return desc_.extent;
    }
    [[nodiscard]] rhi::ExternalTextureFormat format() const override {
        return desc_.format;
    }
    [[nodiscard]] rhi::YuvColorInfo color() const override {
        return desc_.color;
    }
    void acquire(std::uint64_t producer_value) override;
    [[nodiscard]] std::uint64_t release() override;

    [[nodiscard]] const std::shared_ptr<VulkanExternalImage>& image() const {
        return image_;
    }

    // The edges queued since the last submission that used the texture; taking them clears them.
    [[nodiscard]] rhi::ExternalFenceEdges::Pending take_edges() const {
        return edges_.take();
    }

private:
    rhi::ExternalTextureDesc desc_;
    std::shared_ptr<VulkanExternalImage> image_;
    // Consumed by a command list, which holds the texture const like every other bound resource.
    mutable rhi::ExternalFenceEdges edges_;
};

} // namespace tessera::rendering::vulkan
