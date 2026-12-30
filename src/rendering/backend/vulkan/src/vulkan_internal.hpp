// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/device.hpp"
#include "vulkan_draw3d_mapping.hpp"
#include "vulkan_injected_fault.hpp"
#include "vulkan_memory_category.hpp"
#include "vulkan_texture_math.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <shared_mutex>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>
#include <volk.h>

// VMA annotates pointers with _Nullable/_Nonnull, a Clang extension that -Werror would reject.
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wnullability-extension"
#pragma clang diagnostic ignored "-Wnullability-completeness"
#endif
#include <vk_mem_alloc.h>
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

// Presentation surfaces exist only on platforms whose WSI extension is compiled in. Everything
// else keeps the offscreen device and reports SwapchainError::NotSupported.
#if defined(VK_USE_PLATFORM_WIN32_KHR) || defined(VK_USE_PLATFORM_XLIB_KHR) ||                     \
    defined(VK_USE_PLATFORM_WAYLAND_KHR) || defined(VK_USE_PLATFORM_ANDROID_KHR)
#define TESSERA_VULKAN_HAS_PRESENT_SURFACE 1
#endif

#include "vulkan_render_target.hpp"

namespace tessera::rendering::vulkan {

// volk keeps one process-wide table of entry points, and every new instance or device rewrites it.
// Held exclusively around those loads and shared by work on other threads (pipeline builds).
inline std::shared_mutex& volk_table_mutex() {
    static std::shared_mutex mutex;
    return mutex;
}

class VulkanDevice;

// The presentation surface family a device was created for (issue #155): the compiled-in families
// are probed at creation and `desc_.surface` (or, for Auto, the session environment) selects one.
// A build may carry both Xlib and Wayland support; only the selected family is accepted by
// create_swapchain(), so a Wayland device never tries to build an Xlib surface from wl_surface*.
// `NoPlatform` rather than `None` because <X11/Xlib.h> defines `None` as a macro.
enum class PresentPlatform : std::uint8_t { NoPlatform, Win32, Xlib, Wayland, Android };

// Validation message counter plumbing (vulkan_validation.cpp; public accessors in
// tessera/rendering/vulkan/vulkan_validation.hpp). Only the debug callback writes it.
void record_validation_message() noexcept;
void mark_validation_active() noexcept;

// Test seam (compiled in when TESSERA_VULKAN_TEST_HOOKS is defined) that reports a loss from the
// next matching operation instead of waiting for a real GPU reset. The enumerators live in
// vulkan_injected_fault.hpp, which this header includes: that keeps this one within its size budget
// and lets the OOM fault (issue #705) sit beside the loss faults it shares a consumer with.

// RHI objects are only ever created by the matching device, so passing one from another backend is
// a contract violation, not a runtime condition. Debug builds verify the type; release builds do
// a plain static_cast so the frame path pays for no RTTI.
template<typename To, typename From> To& vulkan_cast(From& from) {
    assert(dynamic_cast<To*>(&from) != nullptr && "RHI object belongs to a different backend");
    return static_cast<To&>(from);
}

inline void check_vk(VkResult result, const char* what) {
    if (result != VK_SUCCESS) {
        throw std::runtime_error(std::string(what) + " failed (VkResult=" +
                                 std::to_string(static_cast<int>(result)) + ")");
    }
}

inline VkFormat to_vk_format(rhi::TextureFormat format) {
    switch (format) {
    case rhi::TextureFormat::R8G8B8A8Unorm:
        return VK_FORMAT_R8G8B8A8_UNORM;
    case rhi::TextureFormat::R8Unorm:
        return VK_FORMAT_R8_UNORM;
    case rhi::TextureFormat::B8G8R8A8Unorm:
        return VK_FORMAT_B8G8R8A8_UNORM;
    case rhi::TextureFormat::R8G8B8A8Srgb:
        return VK_FORMAT_R8G8B8A8_SRGB;
    case rhi::TextureFormat::B8G8R8A8Srgb:
        return VK_FORMAT_B8G8R8A8_SRGB;
    case rhi::TextureFormat::Depth32Float:
        // RHI 1.28 (slice 3): the viewer's depth attachment format. It is never color-renderable,
        // so color call sites refuse it by format first (create_render_target /
        // create_texture); only the owned depth image maps it.
        return VK_FORMAT_D32_SFLOAT;
    }
    return VK_FORMAT_UNDEFINED;
}

inline VkFormat to_vk_vertex_format(rhi::VertexFormat format) {
    switch (format) {
    case rhi::VertexFormat::Float:
        return VK_FORMAT_R32_SFLOAT;
    case rhi::VertexFormat::Float2:
        return VK_FORMAT_R32G32_SFLOAT;
    case rhi::VertexFormat::Float3:
        return VK_FORMAT_R32G32B32_SFLOAT;
    case rhi::VertexFormat::Float4:
        return VK_FORMAT_R32G32B32A32_SFLOAT;
    case rhi::VertexFormat::UByte4Norm:
        return VK_FORMAT_R8G8B8A8_UNORM;
    case rhi::VertexFormat::UInt:
        return VK_FORMAT_R32_UINT;
    }
    return VK_FORMAT_UNDEFINED;
}

inline VkSampleCountFlagBits to_vk_sample_count(std::uint32_t sample_count) {
    switch (sample_count) {
    case 1:
        return VK_SAMPLE_COUNT_1_BIT;
    case 4:
        return VK_SAMPLE_COUNT_4_BIT;
    default:
        break;
    }
    return VK_SAMPLE_COUNT_1_BIT;
}

// Rejects unsupported sample counts with an explicit value instead of silently lowering them.
inline std::uint32_t checked_sample_count(std::uint32_t sample_count, const char* what) {
    if (!rhi::is_supported_sample_count(sample_count)) {
        throw std::invalid_argument(std::string(what) + ": unsupported sample count " +
                                    std::to_string(sample_count) + " (expected 1 or 4)");
    }
    return sample_count;
}

inline VkFilter to_vk_filter(rhi::Filter filter) {
    return filter == rhi::Filter::Linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
}

inline VkSamplerAddressMode to_vk_address(rhi::AddressMode mode) {
    return mode == rhi::AddressMode::Repeat ? VK_SAMPLER_ADDRESS_MODE_REPEAT
                                            : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
}

inline VkAttachmentLoadOp to_vk_load_op(rhi::LoadOp op) {
    switch (op) {
    case rhi::LoadOp::Clear:
        return VK_ATTACHMENT_LOAD_OP_CLEAR;
    case rhi::LoadOp::Load:
        return VK_ATTACHMENT_LOAD_OP_LOAD;
    case rhi::LoadOp::DontCare:
        return VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    }
    return VK_ATTACHMENT_LOAD_OP_CLEAR;
}

inline VkAttachmentStoreOp to_vk_store_op(rhi::StoreOp op) {
    return op == rhi::StoreOp::Store ? VK_ATTACHMENT_STORE_OP_STORE
                                     : VK_ATTACHMENT_STORE_OP_DONT_CARE;
}

// The stage/access pair a barrier waits on to make a render target's readable image available in
// its current layout. RHI 1.1 left every offscreen target in TRANSFER_SRC_OPTIMAL; RHI 1.3 adds
// SHADER_READ_ONLY_OPTIMAL (`bind_sampled_target`), so a consumer can no longer assume one state
// and reads the target's tracked layout instead. The mapping lives in vulkan_sampled_target.cpp.
struct LayoutSource {
    VkPipelineStageFlags stage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
    VkAccessFlags access = 0;
};

[[nodiscard]] LayoutSource source_for_layout(VkImageLayout layout);

class VulkanBuffer final : public rhi::Buffer {
public:
    VulkanBuffer(VulkanDevice* owner, std::uint32_t epoch, VmaAllocator allocator, VkBuffer buffer,
                 VmaAllocation allocation, std::size_t size, void* mapped,
                 rhi::BufferUsage usage = rhi::BufferUsage::Vertex)
        : owner_(owner),
          epoch_(epoch),
          allocator_(allocator),
          buffer_(buffer),
          allocation_(allocation),
          size_(size),
          mapped_(mapped),
          usage_(usage) {}

    ~VulkanBuffer() override;

    [[nodiscard]] std::size_t size() const override {
        return size_;
    }
    void write(const void* data, std::size_t size, std::size_t offset) override;
    void read(void* data, std::size_t size, std::size_t offset) const override;
    [[nodiscard]] VkBuffer handle() const {
        return buffer_;
    }
    // What the buffer was created for; bind_storage_buffer rejects a buffer that was not created
    // with BufferUsage::Storage (RHI 1.12, ADR-068).
    [[nodiscard]] rhi::BufferUsage usage() const {
        return usage_;
    }
    // This buffer's storage set, allocated and written on the first call only
    // (vulkan_storage_buffer.cpp).
    [[nodiscard]] VkDescriptorSet storage_set(VulkanDevice& device) const;

private:
    mutable VkDescriptorSet storage_set_ = VK_NULL_HANDLE;
    mutable VkDescriptorPool storage_pool_ = VK_NULL_HANDLE;
    VulkanDevice* owner_ = nullptr;
    std::uint32_t epoch_ = 0;
    VmaAllocator allocator_ = nullptr;
    VkBuffer buffer_ = VK_NULL_HANDLE;
    VmaAllocation allocation_ = nullptr;
    std::size_t size_ = 0;
    void* mapped_ = nullptr;
    rhi::BufferUsage usage_ = rhi::BufferUsage::Vertex;
};

class VulkanTexture final : public rhi::Texture {
public:
    VulkanTexture(VkDevice device, VmaAllocator allocator, VkImage image, VkImageView view,
                  VkSampler sampler, VmaAllocation allocation, VkDescriptorPool descriptor_pool,
                  VkDescriptorSet descriptor_set, rhi::Extent2D extent, rhi::TextureFormat format,
                  VulkanDevice* owner, std::uint32_t epoch, std::uint32_t sample_count = 1,
                  std::uint32_t levels = 1,
                  rhi::MemoryCategory category = rhi::MemoryCategory::Other)
        : device_(device),
          allocator_(allocator),
          image_(image),
          view_(view),
          sampler_(sampler),
          allocation_(allocation),
          descriptor_pool_(descriptor_pool),
          descriptor_set_(descriptor_set),
          extent_(extent),
          format_(format),
          owner_(owner),
          epoch_(epoch),
          sample_count_(sample_count),
          levels_(levels),
          category_(category) {}

    ~VulkanTexture() override;

    [[nodiscard]] rhi::Extent2D extent() const override {
        return extent_;
    }
    [[nodiscard]] rhi::TextureFormat format() const override {
        return format_;
    }
    [[nodiscard]] std::uint32_t sample_count() const override {
        return sample_count_;
    }
    [[nodiscard]] std::uint32_t levels() const override {
        return levels_;
    }
    void write(const void* data, std::size_t size) override;
    void write_region(const rhi::TextureRegion& region, const void* data,
                      std::size_t row_pitch) override;

    [[nodiscard]] VkImage image() const {
        return image_;
    }
    // The sampled view and sampler of this texture, for a descriptor write (RHI 1.7, issue #480
    // part 2: the texture-array set writes one descriptor per bound image).
    [[nodiscard]] VkImageView view() const {
        return view_;
    }
    [[nodiscard]] VkSampler sampler() const {
        return sampler_;
    }
    [[nodiscard]] VkDescriptorSet descriptor_set() const {
        return descriptor_set_;
    }
    [[nodiscard]] std::uint32_t epoch() const {
        return epoch_;
    }

private:
    VkDevice device_ = VK_NULL_HANDLE;
    VmaAllocator allocator_ = nullptr;
    VkImage image_ = VK_NULL_HANDLE;
    VkImageView view_ = VK_NULL_HANDLE;
    VkSampler sampler_ = VK_NULL_HANDLE;
    VmaAllocation allocation_ = nullptr;
    VkDescriptorPool descriptor_pool_ = VK_NULL_HANDLE;
    VkDescriptorSet descriptor_set_ = VK_NULL_HANDLE;
    rhi::Extent2D extent_;
    rhi::TextureFormat format_ = rhi::TextureFormat::R8G8B8A8Unorm;
    VulkanDevice* owner_ = nullptr;
    std::uint32_t epoch_ = 0;
    std::uint32_t sample_count_ = 1;
    std::uint32_t levels_ = 1;
    rhi::MemoryCategory category_ = rhi::MemoryCategory::Other;
};

// The pipeline wrapper lives in vulkan_device_internal.hpp, which is included at the end of this
// file: it grew a storage-buffer flag (ADR-068 slice 3) and this header is at its size baseline.

struct VulkanExternalImage;
class VulkanExternalTexture;

// Command pool, buffer and completion fence for one submission. The device recycles these instead
// of creating and destroying them for every frame.
struct CommandResources {
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer buffer = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
    // Runs before `buffer` when the list uses external textures (RHI 1.37); allocated on first use.
    VkCommandBuffer prologue = VK_NULL_HANDLE;
    // The imports the submission reads, kept until its fence signals.
    std::vector<std::shared_ptr<VulkanExternalImage>> externals;
};

class VulkanCommandList final : public rhi::CommandList {
public:
    VulkanCommandList(VulkanDevice& owner, std::uint32_t epoch, VkDevice device, VkQueue queue,
                      CommandResources resources)
        : owner_(owner),
          epoch_(epoch),
          device_(device),
          queue_(queue),
          resources_(resources),
          buffer_(resources.buffer) {}

    ~VulkanCommandList() override;

    void begin_render_pass(const rhi::RenderTarget& target,
                           const rhi::RenderTargetDesc& desc) override;
    void end_render_pass() override;
    void bind_pipeline(const rhi::Pipeline& pipeline) override;
    void bind_vertex_buffer(const rhi::Buffer& buffer) override;
    // RHI 1.28 (vulkan_draw3d.cpp).
    void bind_index_buffer(const rhi::Buffer& buffer, rhi::IndexType type) override;
    void draw_indexed(std::uint32_t index_count, std::uint32_t first_index = 0,
                      std::int32_t vertex_offset = 0) override;
    void bind_texture(std::uint32_t slot, const rhi::Texture& texture) override;
    void bind_texture_array(std::uint32_t slot,
                            const std::vector<const rhi::Texture*>& textures) override;
    void bind_sampled_target(std::uint32_t slot, const rhi::RenderTarget& target) override;
    // RHI 1.35/1.37 external textures (vulkan_external_texture.cpp).
    void use_external_texture(const rhi::ExternalTexture& texture) override;
    void bind_external_texture(std::uint32_t slot, const rhi::ExternalTexture& texture) override;
    void bind_storage_buffer(std::uint32_t slot, const rhi::Buffer& buffer) override;
    // RHI 1.16 compute (vulkan_compute.cpp).
    void bind_compute_pipeline(const rhi::ComputePipeline& pipeline) override;
    void bind_compute_buffer(std::uint32_t slot, const rhi::Buffer& buffer) override;
    void compute_push_constants(const void* data, std::size_t size) override;
    void dispatch(std::uint32_t x, std::uint32_t y, std::uint32_t z) override;
    void dispatch_indirect(const rhi::Buffer& buffer, std::size_t offset) override;
    void compute_barrier() override;
    void copy_buffer(const rhi::Buffer& source, rhi::Buffer& destination,
                     std::size_t size) override;
    // RHI 1.17 (vulkan_buffer_texture_copy.cpp, ADR-072).
    void copy_buffer_to_texture(const rhi::Buffer& source, rhi::Texture& destination,
                                const rhi::BufferTextureCopy& copy) override;
    // RHI 1.31 abstract resource-state transitions (vulkan_resource_state.cpp, ADR-146).
    void transition_resources(std::span<const rhi::ResourceStateTransition> transitions) override;
    void set_viewport(const rhi::Viewport& viewport) override;
    void set_scissor(const rhi::Scissor& scissor) override;
    void push_constants(const void* data, std::size_t size) override;
    void draw(std::uint32_t vertex_count, std::uint32_t first_vertex = 0) override;
    void copy_target_to_buffer(const rhi::RenderTarget& target, rhi::Buffer& buffer) override;
    void copy_target_region(const rhi::RenderTarget& source, const rhi::Scissor& source_region,
                            const rhi::RenderTarget& destination,
                            rhi::Offset2D destination_offset = {}) override;
    void copy_target_regions(const rhi::RenderTarget& source, std::span<const rhi::Scissor> regions,
                             const rhi::RenderTarget& destination) override;
    void blit_target(const rhi::RenderTarget& source, const rhi::RenderTarget& destination,
                     rhi::Filter filter) override;
    void submit() override;
    void submit_async() override;
    [[nodiscard]] bool is_complete() const override;
    [[nodiscard]] bool wait(std::uint64_t timeout_ms) override;

    // GPU frame-time signal (docs/design/performance.md section 6.1). See the RHI contract in
    // device.hpp: the pair is recorded in this submission's command buffer and read only after
    // is_complete(). The device ring index is `slot`, and the caller must not reuse a slot whose
    // previous submission is still in flight.
    bool begin_gpu_timestamps(std::uint32_t slot) override;
    [[nodiscard]] bool gpu_frame_time_ms(double& out_ms) const override;
    // Per-pass GPU timestamp pairs (RHI 1.34, ADR-146 landing 6): armed before recording, written
    // around each self-managed pass, read after is_complete(). A pass the executor brackets in a
    // managed render pass cannot be timestamped inside the pass, so its pair stays unwritten and
    // reads as unavailable rather than waiting.
    bool begin_gpu_pass_timestamps(std::uint32_t slot, std::uint32_t pass_count) override;
    void write_gpu_pass_timestamp(std::uint32_t pass, bool begin) override;
    [[nodiscard]] bool gpu_pass_time_ms(std::uint32_t pass, double& out_ms) const override;

private:
    [[nodiscard]] bool usable() const;
    void require_usable(const char* what) const;
    // Records the pair's reset and begin timestamp at the first recording opportunity (a query
    // reset cannot be recorded inside a render pass, and the begin must precede every command).
    void record_timestamp_begin();
    // Begins the command buffer when nothing has yet (compute is the first command of a list).
    void ensure_recording(const char* what);
    // The same without the outside-a-pass rule of the commands above.
    void ensure_begun(const char* what);
    // Records both ownership halves around the list and keeps the imports with the submission.
    void record_external_ownership();
    // The barriers and vkCmdCopyImage calls of copy_target_region(s)
    // (vulkan_command_list_copy.cpp): `regions` go to `offset` when one is given (a single region),
    // else each to its own position.
    void record_target_copy(const VulkanRenderTarget& source, const VulkanRenderTarget& destination,
                            std::span<const rhi::Scissor> regions, const rhi::Offset2D* offset);

    static constexpr std::uint32_t kNoTimestampPair = 0xFFFFFFFFU;

    VulkanDevice& owner_;
    std::uint32_t epoch_ = 0;
    VkDevice device_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    CommandResources resources_;
    VkCommandBuffer buffer_ = VK_NULL_HANDLE;
    VkPipelineLayout current_layout_ = VK_NULL_HANDLE;
    const class VulkanPipeline* current_pipeline_ = nullptr;
    const class VulkanComputePipeline* compute_pipeline_ = nullptr;
    // Indexed-draw state (RHI 1.28, slice 3). The vertex/index binds are command-list state that
    // survives a pass break (like the bound pipeline does), so a viewer records its 3D pass before
    // the window pass and the binds stay valid; begin_render_pass clears the index bind only for a
    // fresh list (see begin_render_pass). The buffer pointer itself owns nothing - the caller keeps
    // the buffer alive until the submission completes, the submit_async contract.
    const VulkanBuffer* index_buffer_ = nullptr;
    rhi::IndexType index_type_ = rhi::IndexType::UInt16;
    std::size_t index_elements_ = 0;
    std::uint32_t index_min_ = 0;
    bool vertex_buffer_bound_ = false;
    std::uint32_t current_pipeline_sample_count_ = 1;
    const VulkanRenderTarget* current_target_ = nullptr;
    // The last target bound by bind_sampled_target(). Recording a render pass on it would sample an
    // image that is simultaneously a color attachment, which is exactly what the call cannot
    // express; begin_render_pass rejects it instead of leaving a descriptor pointing at a
    // transitioned-away layout.
    const VulkanRenderTarget* sampled_target_ = nullptr;
    // External textures this list uses, in first-use order (RHI 1.37).
    std::array<const VulkanExternalTexture*, rhi::kMaxExternalTexturesPerList> externals_{};
    std::uint32_t external_count_ = 0;
    // True when the submission's presentable target was written by blit_target() rather than a
    // render pass: the acquire semaphore wait must then be scoped to the transfer stage.
    bool present_written_by_transfer_ = false;
    bool recording_ = false;
    bool render_pass_active_ = false;
    bool submitted_ = false;
    std::uint32_t timestamp_pair_ = kNoTimestampPair;
    bool timestamp_begin_pending_ = false;
    bool timestamp_recorded_ = false;
    // Per-pass ring (RHI 1.34): the slot and pair count armed for this list, the pending range
    // reset, and whether any end timestamp was written.
    std::uint32_t pass_timestamp_slot_ = kNoTimestampPair;
    std::uint32_t pass_timestamp_count_ = 0;
    bool pass_timestamp_reset_pending_ = false;
    bool pass_timestamps_recorded_ = false;
    // Cached completion so a finished list stops querying the fence.
    mutable bool complete_ = false;
};

} // namespace tessera::rendering::vulkan

#include "vulkan_device_internal.hpp"
