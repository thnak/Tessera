// SPDX-License-Identifier: MIT
//
// What two compute pipelines of the same description share: the driver's compiled pipeline and its
// two layouts. Each ComputePipeline still owns its descriptor set, so batches in flight bind
// independently, but only the first one of a description pays for the shader compile.

#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>
#include <volk.h>

namespace tessera::rendering::vulkan {

struct ComputeProgram {
    ComputeProgram() = default;
    ComputeProgram(const ComputeProgram&) = delete;
    ComputeProgram& operator=(const ComputeProgram&) = delete;
    ~ComputeProgram() {
        if (abandoned) {
            return; // the device generation that owns the handles is gone
        }
        if (pipeline != VK_NULL_HANDLE) {
            vkDestroyPipeline(device, pipeline, nullptr);
        }
        if (layout != VK_NULL_HANDLE) {
            vkDestroyPipelineLayout(device, layout, nullptr);
        }
        if (set_layout != VK_NULL_HANDLE) {
            vkDestroyDescriptorSetLayout(device, set_layout, nullptr);
        }
    }

    // The key.
    std::vector<std::uint32_t> spirv;
    std::uint32_t epoch = 0;
    std::uint32_t storage_buffer_count = 0;
    std::uint32_t push_constant_size = 0;

    VkDevice device = VK_NULL_HANDLE;
    VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
    bool abandoned = false;
};

// Holds no ownership: a program lives as long as a pipeline that uses it.
struct ComputeProgramCache {
    std::mutex mutex;
    std::vector<std::weak_ptr<ComputeProgram>> entries;
};

} // namespace tessera::rendering::vulkan
