// SPDX-License-Identifier: MIT
//
// Draw 3D on Vulkan (RHI 1.28, ADR-099 slice 3): the capability derivation probed once at device
// creation, and the indexed-draw commands. Split out of vulkan_device.cpp / vulkan_command_list.cpp
// (both at their size ceilings) because it is one responsibility - everything the backend needs to
// answer "can this device draw a mesh, and with what state".

#include "vulkan_internal.hpp"

#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace tessera::rendering::vulkan {
namespace {

constexpr VkFormatFeatureFlags kDepthAttachmentFeatures =
    VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT;

// Whether `format` supports `samples` as a `usage` image (same query supports_sample_count makes
// for color). A device that cannot prove the joint support answers false, so the capability stays
// honest instead of optimistic.
bool image_supports_samples(VkPhysicalDevice physical_device, VkFormat format, VkImageUsageFlags usage,
                            VkSampleCountFlagBits samples) {
    if (physical_device == VK_NULL_HANDLE) {
        return false;
    }
    VkImageFormatProperties properties{};
    const VkResult result = vkGetPhysicalDeviceImageFormatProperties(
        physical_device, format, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL, usage, 0, &properties);
    if (result != VK_SUCCESS) {
        return false;
    }
    return (properties.sampleCounts & samples) != 0;
}

} // namespace

void VulkanDevice::probe_draw3d_capabilities() {
    rhi::Draw3dCapabilities caps{};
    if (physical_device_ == VK_NULL_HANDLE) {
        draw3d_caps_ = caps;
        return;
    }
    const VkFormat depth_format = to_vk_format(rhi::TextureFormat::Depth32Float);
    VkFormatProperties depth_properties{};
    vkGetPhysicalDeviceFormatProperties(physical_device_, depth_format, &depth_properties);
    caps.depth_attachment =
        (depth_properties.optimalTilingFeatures & kDepthAttachmentFeatures) ==
            kDepthAttachmentFeatures &&
        image_supports_samples(physical_device_, depth_format,
                               VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
                               VK_SAMPLE_COUNT_1_BIT);
    // Indexed draws need no feature enablement on a Vulkan 1.3 device: vkCmdBindIndexBuffer and
    // UINT32 indices are core. What must be provable is that the depth format exists, so a device
    // that cannot make a depth image never claims it can draw into one.
    caps.indexed_draw = caps.depth_attachment;
    caps.uint32_indices = caps.depth_attachment;
    // 4x depth needs the joint support: a 4-sample D32 image, and a 4-sample color image the
    // viewer pairs it with (R8G8B8A8Unorm, the format every 3D target in V1 uses).
    caps.depth_with_msaa4 =
        caps.depth_attachment &&
        image_supports_samples(physical_device_, depth_format,
                               VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
                               VK_SAMPLE_COUNT_4_BIT) &&
        image_supports_samples(physical_device_,
                               to_vk_format(rhi::TextureFormat::R8G8B8A8Unorm),
                               VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, VK_SAMPLE_COUNT_4_BIT);
    draw3d_caps_ = caps;
}

void VulkanCommandList::bind_index_buffer(const rhi::Buffer& buffer, rhi::IndexType type) {
    require_usable("bind_index_buffer");
    const auto& vulkan_buffer = vulkan_cast<const VulkanBuffer>(buffer);
    // Rule 3 (ADR-099 4.3), validated before device support, exactly as the null backend does.
    if (!owner_.draw3d_capabilities().indexed_draw) {
        throw std::runtime_error("bind_index_buffer: this device has no indexed draw "
                                 "(draw3d_capabilities().indexed_draw is false)");
    }
    if (vulkan_buffer.usage() != rhi::BufferUsage::Index) {
        throw std::invalid_argument("bind_index_buffer: the buffer must have BufferUsage::Index");
    }
    const std::size_t stride = rhi::index_type_bytes(type);
    if (vulkan_buffer.size() % stride != 0) {
        throw std::invalid_argument(
            "bind_index_buffer: the buffer size is not a multiple of the index size");
    }
    if (type == rhi::IndexType::UInt32 && !owner_.draw3d_capabilities().uint32_indices) {
        throw std::runtime_error("bind_index_buffer: 32-bit indices are not supported "
                                 "(draw3d_capabilities().uint32_indices is false)");
    }
    // The smallest index bounds vertex_offset (rule 3). The buffer is host-mapped (Index buffers
    // are sequential-write), so the read is a plain memcpy of its current bytes.
    const std::size_t count = vulkan_buffer.size() / stride;
    std::vector<std::uint8_t> bytes(vulkan_buffer.size());
    vulkan_buffer.read(bytes.data(), bytes.size(), 0);
    std::uint32_t smallest = 0;
    for (std::size_t index = 0; index < count; ++index) {
        std::uint32_t value = 0;
        std::memcpy(&value, bytes.data() + index * stride, stride);
        if (index == 0 || value < smallest) {
            smallest = value;
        }
    }
    index_buffer_ = &vulkan_buffer;
    index_type_ = type;
    index_elements_ = count;
    index_min_ = smallest;
    vkCmdBindIndexBuffer(buffer_, vulkan_buffer.handle(), 0,
                         type == rhi::IndexType::UInt32 ? VK_INDEX_TYPE_UINT32
                                                        : VK_INDEX_TYPE_UINT16);
}

void VulkanCommandList::draw_indexed(std::uint32_t index_count, std::uint32_t first_index,
                                     std::int32_t vertex_offset) {
    if (!usable()) {
        return;
    }
    // Rule 3/2 validation, mirroring the null backend exactly (null_draw3d.cpp is the spec).
    if (!owner_.draw3d_capabilities().indexed_draw) {
        throw std::runtime_error("draw_indexed: this device has no indexed draw "
                                 "(draw3d_capabilities().indexed_draw is false)");
    }
    if (index_buffer_ == nullptr) {
        throw std::invalid_argument("draw_indexed: no index buffer is bound");
    }
    if (!vertex_buffer_bound_) {
        throw std::invalid_argument("draw_indexed: no vertex buffer is bound");
    }
    if (current_pipeline_ == nullptr) {
        throw std::logic_error("draw_indexed: no pipeline is bound");
    }
    if (!rhi::indexed_draw_fits(index_count, first_index, index_elements_)) {
        throw std::invalid_argument("draw_indexed: index_count past the bound index buffer");
    }
    if (!rhi::valid_vertex_offset(vertex_offset, index_min_)) {
        throw std::invalid_argument("draw_indexed: vertex_offset addresses below vertex 0");
    }
    if (current_pipeline_->topology() == rhi::PrimitiveTopology::LineList &&
        index_count % 2U != 0U) {
        throw std::invalid_argument("draw_indexed: a LineList draw needs an even index count");
    }
    const bool pass_has_depth = current_target_ != nullptr && current_target_->has_depth();
    if (!rhi::depth_state_fits_pass(current_pipeline_->depth_state(), pass_has_depth)) {
        throw std::invalid_argument(
            "draw_indexed: the bound pipeline tests or writes depth but the pass target "
            "has none");
    }
    vkCmdDrawIndexed(buffer_, index_count, 1, first_index, vertex_offset, 0);
}

} // namespace tessera::rendering::vulkan
