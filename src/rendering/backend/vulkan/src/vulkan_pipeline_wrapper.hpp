// SPDX-License-Identifier: MIT
//
// The pipeline wrapper (RHI 1.28 slice 3 split): a compiled graphics pipeline plus its layout,
// the depth/topology state the command list validates draws against, and the storage-buffer
// declaration flag. Split out of vulkan_device_internal.hpp, which crossed the size limit once
// the wrapper grew its draw-3D state.

#pragma once

#include "tessera/rendering/rhi/device.hpp"

#include <volk.h>

namespace tessera::rendering::vulkan {

class VulkanDevice;

// The pipeline wrapper. It lives here rather than in vulkan_internal.hpp because that header is at
// its size baseline and this one has room; the split is by responsibility either way, since this
// header is the device's own state and a pipeline is a device-owned resource.
class VulkanPipeline final : public rhi::Pipeline {
public:
    VulkanPipeline(VulkanDevice* owner, std::uint32_t epoch, VkDevice device, VkPipeline pipeline,
                   VkPipelineLayout layout, std::uint32_t sample_count,
                   bool declares_storage_buffer = false,
                   rhi::DepthState depth_state = rhi::DepthState{},
                   rhi::PrimitiveTopology topology = rhi::PrimitiveTopology::TriangleList,
                   bool samples_nv12 = false)
        : owner_(owner),
          epoch_(epoch),
          device_(device),
          pipeline_(pipeline),
          layout_(layout),
          sample_count_(sample_count),
          declares_storage_buffer_(declares_storage_buffer),
          depth_state_(depth_state),
          topology_(topology),
          samples_nv12_(samples_nv12) {}

    ~VulkanPipeline() override;

    [[nodiscard]] VkPipeline handle() const {
        return pipeline_;
    }
    [[nodiscard]] VkPipelineLayout layout() const {
        return layout_;
    }
    [[nodiscard]] std::uint32_t epoch() const {
        return epoch_;
    }
    [[nodiscard]] std::uint32_t sample_count() const override {
        return sample_count_;
    }
    // True when the pipeline's layout declares the clip-record storage buffer (ADR-068 slice 3), so
    // a caller can ask before binding one.
    [[nodiscard]] bool declares_storage_buffer() const override {
        return declares_storage_buffer_;
    }
    [[nodiscard]] bool samples_nv12() const override {
        return samples_nv12_;
    }
    // Draw-3D state the command list validates a draw against (RHI 1.28, slice 3): the depth
    // test/write pair decides whether the pass target must own depth, and the topology decides
    // whether an indexed count must be even.
    [[nodiscard]] rhi::DepthState depth_state() const {
        return depth_state_;
    }
    [[nodiscard]] rhi::PrimitiveTopology topology() const {
        return topology_;
    }

private:
    VulkanDevice* owner_ = nullptr;
    std::uint32_t epoch_ = 0;
    VkDevice device_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    std::uint32_t sample_count_ = 1;
    bool declares_storage_buffer_ = false;
    rhi::DepthState depth_state_{};
    rhi::PrimitiveTopology topology_ = rhi::PrimitiveTopology::TriangleList;
    bool samples_nv12_ = false;
};

} // namespace tessera::rendering::vulkan
