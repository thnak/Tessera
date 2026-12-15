// SPDX-License-Identifier: MIT
//
// The render-target wrapper (and the FrameSyncBinding it publishes to the swapchain), split out
// of vulkan_internal.hpp because that header is at its size baseline: the target owns the color,
// resolve and depth images a pass binds, and tracks the layout and content state command
// recording transitions from.

#pragma once

#include "tessera/rendering/rhi/device.hpp"
#include "vulkan_texture_math.hpp"

#include <volk.h>

namespace tessera::rendering::vulkan {

class VulkanDevice;

// Frame-pacing binding a swapchain publishes on an acquired image target (docs/design/gpu/frames.md
// section 5.1). The submission that renders the image waits on the slot's binary acquire semaphore
// and signals the swapchain's timeline value, so the swapchain can decide slot reuse by a counter
// query instead of a fence wait. Targets that are not swapchain images leave it empty.
struct FrameSyncBinding {
    VkSemaphore acquire = VK_NULL_HANDLE;
    VkSemaphore timeline = VK_NULL_HANDLE;
    std::uint64_t value = 0;
};

class VulkanRenderTarget final : public rhi::RenderTarget {
public:
    VulkanRenderTarget(VulkanDevice* owner, std::uint32_t epoch, VkDevice device,
                       VmaAllocator allocator, VkImage image, VkImageView view,
                       VmaAllocation allocation, rhi::Extent2D extent, rhi::TextureFormat format,
                       bool owns = true, bool presentable = false,
                       VkImage resolve_image = VK_NULL_HANDLE,
                       VkImageView resolve_view = VK_NULL_HANDLE,
                       VmaAllocation resolve_allocation = nullptr, std::uint32_t sample_count = 1,
                       rhi::Filter filter = rhi::Filter::Linear,
                       rhi::AddressMode address = rhi::AddressMode::ClampToEdge,
                       VkImage depth_image = VK_NULL_HANDLE,
                       VkImageView depth_view = VK_NULL_HANDLE,
                       VmaAllocation depth_allocation = nullptr, bool has_depth = false)
        : owner_(owner),
          epoch_(epoch),
          device_(device),
          allocator_(allocator),
          image_(image),
          view_(view),
          allocation_(allocation),
          resolve_image_(resolve_image),
          resolve_view_(resolve_view),
          resolve_allocation_(resolve_allocation),
          depth_image_(depth_image),
          depth_view_(depth_view),
          depth_allocation_(depth_allocation),
          has_depth_(has_depth),
          extent_(extent),
          format_(format),
          owns_(owns),
          presentable_(presentable),
          sample_count_(sample_count),
          filter_(filter),
          address_(address) {}

    ~VulkanRenderTarget() override;

    [[nodiscard]] rhi::Extent2D extent() const override {
        return extent_;
    }
    [[nodiscard]] rhi::TextureFormat format() const override {
        return format_;
    }
    [[nodiscard]] std::uint32_t sample_count() const override {
        return sample_count_;
    }
    [[nodiscard]] VkImage image() const {
        return image_;
    }
    [[nodiscard]] VkImageView view() const {
        return view_;
    }
    // RHI 1.3 sampled view: the target is read through its 1-sample image, which is the resolve
    // image for a 4x target - the same image readback and copy_target_region observe.
    [[nodiscard]] VkImageView sampled_view() const {
        return resolve_view_ != VK_NULL_HANDLE ? resolve_view_ : view_;
    }
    [[nodiscard]] rhi::Filter filter() const override {
        return filter_;
    }
    [[nodiscard]] rhi::AddressMode address() const override {
        return address_;
    }
    // Resolved 1-sample image for 4x targets; identical to image() for 1-sample targets.
    [[nodiscard]] VkImage readback_image() const {
        return resolve_image_ != VK_NULL_HANDLE ? resolve_image_ : image_;
    }
    [[nodiscard]] VkImage resolve_image() const {
        return resolve_image_;
    }
    [[nodiscard]] VkImageView resolve_view() const {
        return resolve_view_;
    }
    [[nodiscard]] bool presentable() const override {
        return presentable_;
    }
    // RHI 1.28 (slice 3): the owned depth image's view, or null for a color-only target. The depth
    // image is never sampled in V1, so there is no sampled accessor.
    [[nodiscard]] bool has_depth() const override {
        return has_depth_;
    }
    [[nodiscard]] VkImageView depth_view() const {
        return depth_view_;
    }
    [[nodiscard]] VkImage depth_image() const {
        return depth_image_;
    }

    // Layout of the readable image (image() for a 1-sample target, resolve_image() for 4x). Command
    // recording tracks it - like content_initialized_ - so the next operation transitions from the
    // state the previous one left instead of assuming one (RHI 1.3: a target can be in
    // TRANSFER_SRC after a render pass/copy/blit, or SHADER_READ_ONLY after a sampled bind).
    void mark_image_layout(VkImageLayout layout) const {
        image_layout_ = layout;
    }
    [[nodiscard]] VkImageLayout image_layout() const {
        return image_layout_;
    }

    // Lazily created sampled-view state (sampler + descriptor set(s); bodies in
    // vulkan_sampled_target.cpp): created once at the first bind, freed with the target, so a
    // steady-state sampled bind allocates nothing.
    [[nodiscard]] VkSampler sampled_sampler() const;
    [[nodiscard]] VkDescriptorSet sampled_descriptor_set() const;
    void set_sampled_descriptor(VkSampler sampler, VkDescriptorSet descriptor_set,
                                VkDescriptorPool pool) const;
    [[nodiscard]] VkDescriptorSet second_sampled_descriptor_set() const;
    void set_second_sampled_descriptor(VkDescriptorSet descriptor_set, VkDescriptorPool pool) const;

    // Swapchain images carry a binary semaphore (owned by the swapchain). A render submission
    // signals it and present waits on it, so present never races the GPU's rendering. The
    // pending flag says a signal is outstanding; it is const-qualified state because command
    // lists hold targets through const pointers.
    void set_render_finished_semaphore(VkSemaphore semaphore) {
        render_finished_ = semaphore;
    }
    [[nodiscard]] VkSemaphore render_finished_semaphore() const {
        return render_finished_;
    }
    void set_render_pending(bool pending) const {
        render_pending_ = pending;
    }
    [[nodiscard]] bool render_pending() const {
        return render_pending_;
    }

    // Timeline-pacing binding of the frame this image was acquired for: the slot's binary acquire
    // semaphore plus the swapchain timeline value the render submission must signal. `pending` is
    // the "not submitted yet" half of the same contract render_pending() has for the present
    // semaphore, so a second render to one image before present cannot signal a value twice.
    void set_frame_sync(const FrameSyncBinding& binding) const {
        frame_sync_ = binding;
        frame_sync_pending_ = binding.timeline != VK_NULL_HANDLE;
    }
    [[nodiscard]] const FrameSyncBinding& frame_sync() const {
        return frame_sync_;
    }
    [[nodiscard]] bool frame_sync_pending() const {
        return frame_sync_pending_;
    }
    void mark_frame_submitted() const {
        frame_sync_pending_ = false;
    }

    // True once this render target has been rendered to at least once since creation. A fresh
    // target image is UNDEFINED, so a preserving (LoadOp::Load) pass must transition from
    // UNDEFINED instead of assuming the layout the target would have after a first render
    // (PRESENT_SRC for swapchain images, TRANSFER_SRC for offscreen readback targets,
    // COLOR_ATTACHMENT_OPTIMAL for multisampled images). Mutable because command lists hold
    // targets as const.
    void mark_content_initialized() const {
        content_initialized_ = true;
    }
    [[nodiscard]] bool content_initialized() const {
        return content_initialized_;
    }

    // RHI 1.25 (ADR-083): a swapchain image created with TRANSFER_SRC usage may be a copy source
    // (the frame target's retention canary). Set once by the swapchain for each image it creates.
    void set_transfer_source(bool transfer_source) {
        transfer_source_ = transfer_source;
    }
    [[nodiscard]] bool transfer_source() const {
        return transfer_source_;
    }

private:
    VulkanDevice* owner_ = nullptr;
    std::uint32_t epoch_ = 0;
    VkDevice device_ = VK_NULL_HANDLE;
    VmaAllocator allocator_ = nullptr;
    VkImage image_ = VK_NULL_HANDLE;
    VkImageView view_ = VK_NULL_HANDLE;
    VmaAllocation allocation_ = nullptr;
    VkImage resolve_image_ = VK_NULL_HANDLE;
    VkImageView resolve_view_ = VK_NULL_HANDLE;
    VmaAllocation resolve_allocation_ = nullptr;
    VkImage depth_image_ = VK_NULL_HANDLE;
    VkImageView depth_view_ = VK_NULL_HANDLE;
    VmaAllocation depth_allocation_ = nullptr;
    bool has_depth_ = false;
    rhi::Extent2D extent_;
    rhi::TextureFormat format_ = rhi::TextureFormat::R8G8B8A8Unorm;
    bool owns_ = true;
    bool presentable_ = false;
    std::uint32_t sample_count_ = 1;
    rhi::Filter filter_ = rhi::Filter::Linear;
    rhi::AddressMode address_ = rhi::AddressMode::ClampToEdge;
    mutable VkImageLayout image_layout_ = VK_IMAGE_LAYOUT_UNDEFINED;
    mutable VkSampler sampler_ = VK_NULL_HANDLE;
    mutable VkDescriptorSet descriptor_set_ = VK_NULL_HANDLE;
    mutable VkDescriptorPool descriptor_pool_ = VK_NULL_HANDLE;
    mutable VkDescriptorSet second_descriptor_set_ = VK_NULL_HANDLE;
    mutable VkDescriptorPool second_descriptor_pool_ = VK_NULL_HANDLE;
    VkSemaphore render_finished_ = VK_NULL_HANDLE;
    mutable bool render_pending_ = false;
    mutable bool content_initialized_ = false;
    mutable FrameSyncBinding frame_sync_;
    mutable bool frame_sync_pending_ = false;
    bool transfer_source_ = false;
};

} // namespace tessera::rendering::vulkan
