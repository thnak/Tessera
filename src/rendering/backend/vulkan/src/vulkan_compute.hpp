// SPDX-License-Identifier: MIT
//
// The compute pipeline wrapper (RHI 1.16, issue #683). Kept out of vulkan_internal.hpp and
// vulkan_device_internal.hpp, which are at their size baselines.

#pragma once

#include "vulkan_internal.hpp"

#include <memory>
#include <utility>

namespace tessera::rendering::vulkan {

class VulkanComputePipeline final : public rhi::ComputePipeline {
public:
    VulkanComputePipeline(VulkanDevice* owner, std::uint32_t epoch, VkDevice device,
                          std::shared_ptr<ComputeProgram> program, VkDescriptorPool pool,
                          VkDescriptorSet set)
        : owner_(owner),
          epoch_(epoch),
          device_(device),
          program_(std::move(program)),
          pool_(pool),
          set_(set) {}

    ~VulkanComputePipeline() override;

    [[nodiscard]] std::uint32_t storage_buffer_count() const override {
        return program_->storage_buffer_count;
    }
    [[nodiscard]] VkPipeline handle() const {
        return program_->pipeline;
    }
    [[nodiscard]] VkPipelineLayout layout() const {
        return program_->layout;
    }
    [[nodiscard]] VkDescriptorSet set() const {
        return set_;
    }
    [[nodiscard]] std::uint32_t epoch() const {
        return epoch_;
    }
    [[nodiscard]] std::uint32_t push_constant_size() const {
        return program_->push_constant_size;
    }

private:
    VulkanDevice* owner_ = nullptr;
    std::uint32_t epoch_ = 0;
    VkDevice device_ = VK_NULL_HANDLE;
    std::shared_ptr<ComputeProgram> program_;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    VkDescriptorSet set_ = VK_NULL_HANDLE;
};

} // namespace tessera::rendering::vulkan
