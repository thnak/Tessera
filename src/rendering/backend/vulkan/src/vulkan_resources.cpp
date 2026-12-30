// SPDX-License-Identifier: MIT

#include "vulkan_internal.hpp"

#include <cstring>
#include <stdexcept>

namespace tessera::rendering::vulkan {

VulkanBuffer::~VulkanBuffer() {
    if (owner_ != nullptr) {
        if (buffer_ != VK_NULL_HANDLE && owner_->destroyable_epoch(epoch_)) {
            if (storage_set_ != VK_NULL_HANDLE) {
                vkFreeDescriptorSets(owner_->device(), storage_pool_, 1, &storage_set_);
            }
            vmaDestroyBuffer(allocator_, buffer_, allocation_);
        }
        owner_->account_buffer(-static_cast<std::int64_t>(size_), epoch_);
        owner_->account_category(buffer_category(usage_), -static_cast<std::int64_t>(size_),
                                 epoch_);
        owner_->resource_destroyed();
        return;
    }
    if (buffer_ != VK_NULL_HANDLE) {
        vmaDestroyBuffer(allocator_, buffer_, allocation_);
    }
}

namespace {

// A range outside the buffer is a caller bug; dropping the write silently would corrupt the frame
// without any trace. The comparison avoids overflowing offset + size.
void check_range(std::size_t buffer_size, std::size_t size, std::size_t offset, const char* what) {
    if (size > buffer_size || offset > buffer_size - size) {
        throw std::out_of_range(std::string(what) + ": range exceeds the buffer size");
    }
}

} // namespace

void VulkanBuffer::write(const void* data, std::size_t size, std::size_t offset) {
    check_range(size_, size, offset, "VulkanBuffer::write");
    if (owner_ != nullptr && !owner_->usable_epoch(epoch_)) {
        throw std::runtime_error("VulkanBuffer::write: buffer belongs to a lost device generation");
    }
    if (mapped_ != nullptr) {
        std::memcpy(static_cast<std::uint8_t*>(mapped_) + offset, data, size);
        return;
    }
    if (usage_ == rhi::BufferUsage::Storage) {
        // A gpu_read_write storage buffer lives in device memory (RHI 1.16): mapping it would be a
        // validation error, so refuse it here with the documented exception.
        throw std::runtime_error(
            "VulkanBuffer::write: a gpu_read_write buffer is not host-mappable");
    }

    void* mapped = nullptr;
    check_vk(vmaMapMemory(allocator_, allocation_, &mapped), "vmaMapMemory(write)");
    std::memcpy(static_cast<std::uint8_t*>(mapped) + offset, data, size);
    vmaUnmapMemory(allocator_, allocation_);
}

void VulkanBuffer::read(void* data, std::size_t size, std::size_t offset) const {
    check_range(size_, size, offset, "VulkanBuffer::read");
    if (owner_ != nullptr && !owner_->usable_epoch(epoch_)) {
        throw std::runtime_error("VulkanBuffer::read: buffer belongs to a lost device generation");
    }
    if (mapped_ != nullptr) {
        std::memcpy(data, static_cast<const std::uint8_t*>(mapped_) + offset, size);
        return;
    }
    if (usage_ == rhi::BufferUsage::Storage) {
        throw std::runtime_error(
            "VulkanBuffer::read: a gpu_read_write buffer is not host-mappable");
    }

    void* mapped = nullptr;
    check_vk(vmaMapMemory(allocator_, allocation_, &mapped), "vmaMapMemory(read)");
    std::memcpy(data, static_cast<const std::uint8_t*>(mapped) + offset, size);
    vmaUnmapMemory(allocator_, allocation_);
}

VulkanTexture::~VulkanTexture() {
    if (owner_ != nullptr) {
        const std::int64_t texture_size = texture_bytes(extent_, format_, sample_count_, levels_);
        owner_->account_image(-texture_size, epoch_);
        owner_->account_category(category_, -texture_size, epoch_);
    }
    const bool destroy_handles = owner_ == nullptr || owner_->destroyable_epoch(epoch_);
    const auto destroy = [device = device_, allocator = allocator_, image = image_, view = view_,
                          sampler = sampler_, allocation = allocation_, pool = descriptor_pool_,
                          set = descriptor_set_] {
        // Return the set so texture churn (atlas growth, resize) cannot exhaust the fixed-size
        // pool.
        if (set != VK_NULL_HANDLE && pool != VK_NULL_HANDLE) {
            vkFreeDescriptorSets(device, pool, 1, &set);
        }
        if (sampler != VK_NULL_HANDLE) {
            vkDestroySampler(device, sampler, nullptr);
        }
        if (view != VK_NULL_HANDLE) {
            vkDestroyImageView(device, view, nullptr);
        }
        if (image != VK_NULL_HANDLE) {
            vmaDestroyImage(allocator, image, allocation);
        }
    };

    if (!destroy_handles) {
        if (owner_ != nullptr) {
            owner_->resource_destroyed();
        }
        return;
    }

    // Uploads are queued without waiting, so one may still be copying into this image. The
    // device destroys the handles once every upload submitted so far has finished.
    if (owner_ != nullptr) {
        owner_->retire_after_uploads(destroy);
        owner_->resource_destroyed();
    } else {
        destroy();
    }
}

VulkanPipeline::~VulkanPipeline() {
    if (owner_ != nullptr) {
        if (owner_->destroyable_epoch(epoch_)) {
            if (pipeline_ != VK_NULL_HANDLE) {
                vkDestroyPipeline(device_, pipeline_, nullptr);
            }
            if (layout_ != VK_NULL_HANDLE) {
                vkDestroyPipelineLayout(device_, layout_, nullptr);
            }
        }
        owner_->resource_destroyed();
        return;
    }
    if (pipeline_ != VK_NULL_HANDLE) {
        vkDestroyPipeline(device_, pipeline_, nullptr);
    }
    if (layout_ != VK_NULL_HANDLE) {
        vkDestroyPipelineLayout(device_, layout_, nullptr);
    }
}

VulkanRenderTarget::~VulkanRenderTarget() {
    // The sampled view bind_sampled_target() creates lazily (RHI 1.3): release it before the image
    // handles it views, and free the set so target churn cannot exhaust the device's fixed pool.
    // Presentable swapchain images never get one (they are not samplable), but the cleanup is here
    // so the early `!owns_` return below cannot skip it.
    if (owner_ == nullptr || owner_->destroyable_epoch(epoch_)) {
        if (descriptor_set_ != VK_NULL_HANDLE && descriptor_pool_ != VK_NULL_HANDLE) {
            vkFreeDescriptorSets(device_, descriptor_pool_, 1, &descriptor_set_);
        }
        // The second sampled view (RHI 1.27) shares the sampler above but owns its own set.
        if (second_descriptor_set_ != VK_NULL_HANDLE && second_descriptor_pool_ != VK_NULL_HANDLE) {
            vkFreeDescriptorSets(device_, second_descriptor_pool_, 1, &second_descriptor_set_);
        }
        if (sampler_ != VK_NULL_HANDLE) {
            vkDestroySampler(device_, sampler_, nullptr);
        }
    }
    if (!owns_) {
        if (owner_ != nullptr) {
            owner_->resource_destroyed();
        }
        return;
    }
    if (owner_ != nullptr) {
        const std::int64_t target_size =
            render_target_bytes(extent_, format_, sample_count_) +
            (has_depth_ ? depth_target_bytes(extent_, sample_count_) : 0);
        owner_->account_image(-target_size, epoch_);
        owner_->account_category(rhi::MemoryCategory::RenderTarget, -target_size, epoch_);
    }
    const bool destroy_handles = owner_ == nullptr || owner_->destroyable_epoch(epoch_);
    if (destroy_handles) {
        if (depth_view_ != VK_NULL_HANDLE) {
            vkDestroyImageView(device_, depth_view_, nullptr);
        }
        if (depth_image_ != VK_NULL_HANDLE) {
            vmaDestroyImage(allocator_, depth_image_, depth_allocation_);
        }
        if (resolve_view_ != VK_NULL_HANDLE) {
            vkDestroyImageView(device_, resolve_view_, nullptr);
        }
        if (resolve_image_ != VK_NULL_HANDLE) {
            vmaDestroyImage(allocator_, resolve_image_, resolve_allocation_);
        }
        if (view_ != VK_NULL_HANDLE) {
            vkDestroyImageView(device_, view_, nullptr);
        }
        if (image_ != VK_NULL_HANDLE) {
            vmaDestroyImage(allocator_, image_, allocation_);
        }
    }
    if (owner_ != nullptr) {
        owner_->resource_destroyed();
    }
}

} // namespace tessera::rendering::vulkan
