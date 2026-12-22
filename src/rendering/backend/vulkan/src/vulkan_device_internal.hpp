// SPDX-License-Identifier: MIT

#pragma once

// Internal Vulkan device definition, included at the end of vulkan_internal.hpp (which supplies the
// RHI wrapper classes, CommandResources, and InjectedDeviceFault). Do not include it directly.

#include "vulkan_external_sync.hpp"
#include "vulkan_pipeline_wrapper.hpp"
#include "vulkan_texture_timer.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <shared_mutex>
#include <vector>

namespace tessera::rendering::vulkan {

class VulkanTexture;

class VulkanDevice final : public rhi::Device {
public:
    explicit VulkanDevice(const rhi::DeviceDesc& desc);
    ~VulkanDevice() override;

    [[nodiscard]] rhi::Backend backend() const override {
        return rhi::Backend::Vulkan;
    }
    [[nodiscard]] rhi::RhiCapabilities capabilities() const override;
    [[nodiscard]] bool supports_sample_count(rhi::TextureFormat format,
                                             std::uint32_t sample_count) const override;
    // RHI 1.6: a mip chain is blitted with a linear filter, so the format must allow blit source,
    // blit destination and linear filtering with optimal tiling.
    [[nodiscard]] bool supports_texture_mipmaps(rhi::TextureFormat format) const override;
    // The dualSrcBlend feature the physical device reported and this generation enabled
    // (vulkan_instance.cpp create_device()). Re-probed on every device creation, so a recovered
    // device reports the new device's answer; false when the feature is unavailable.
    [[nodiscard]] bool supports_dual_source_blend() const override {
        return dual_source_blend_;
    }
    // RHI 1.7 (issue #480 part 2): the sampled-image array length one descriptor set can hold, or 0
    // when this device cannot index descriptors. Probed and enabled in create_device() from
    // VK_EXT_descriptor_indexing (runtimeDescriptorArray + the per-stage sampled-image indexing
    // features), so a recovered device reports the new device's answer.
    [[nodiscard]] std::uint32_t texture_array_capacity() const override {
        return texture_array_capacity_;
    }
    // RHI 1.12 (ADR-068 slice 1): a read-only storage buffer in the fragment stage is core Vulkan
    // 1.0, so the only honest gate is the per-stage descriptor limit. Probed in create_device()
    // from VkPhysicalDeviceLimits::maxPerStageDescriptorStorageBuffers, so a recovered device
    // reports the new device's answer. A device that reports 0 keeps the push-constant clip path.
    [[nodiscard]] bool supports_storage_buffers() const override {
        return storage_buffer_capacity_ > 0;
    }
    // RHI 1.20 (ADR-076): every batched2d fragment variant (default, texture array) carries the
    // gradient branch and reads it from the record buffer, so the answer is the storage answer. The
    // LCD variant never draws a gradient quad.
    [[nodiscard]] bool supports_analytic_gradients() const override {
        return storage_buffer_capacity_ > 0;
    }
    // RHI 1.27: the second sampled layout is created with the device; a null layout means this
    // generation could not create it and pipelines asking for it refuse creation.
    [[nodiscard]] bool supports_second_sampled_target() const override {
        return second_sampled_layout_ != VK_NULL_HANDLE;
    }
    // RHI 1.28 (ADR-099 slice 3): probed once at device creation (vulkan_draw3d.cpp) from the
    // physical device's format features and image-format sample counts, so a recovered device
    // reports the new device's answer. All-false on a device that cannot make a depth image.
    [[nodiscard]] rhi::Draw3dCapabilities draw3d_capabilities() const override {
        return draw3d_caps_;
    }
    // The RHI timestamp probe: the selected queue family's timestampValidBits, that family's
    // graphics capability, and the device's timestampPeriod (docs/design/performance.md 6.1).
    [[nodiscard]] rhi::GpuTimestampCapability timestamp_capability() const override {
        return timestamp_capability_;
    }
    // Bounded ring of timestamp pairs, allocated once with the device. A pair is reused only after
    // the submission that recorded it completed (the caller owns that slot contract), so a reset
    // never races GPU work still reading the pair. Frame pairs occupy the first
    // `kGpuTimestampSlots` entries; per-pass pairs follow, `kGpuTimestampPasses` per slot (ADR-146
    // landing 6).
    static constexpr std::uint32_t kGpuTimestampSlots = 8;
    static constexpr std::uint32_t kGpuTimestampPasses = 8;
    static constexpr std::uint32_t kGpuTimestampQueryPairs =
        kGpuTimestampSlots * (1 + kGpuTimestampPasses);
    [[nodiscard]] static constexpr std::uint32_t
    gpu_pass_timestamp_pair(std::uint32_t slot, std::uint32_t pass) noexcept {
        return kGpuTimestampSlots + slot * kGpuTimestampPasses + pass;
    }
    [[nodiscard]] VkQueryPool timestamp_query_pool() const {
        return timestamp_query_pool_;
    }
    // Reads a completed timestamp pair; false when it is not ready or its interval is unusable.
    // Never waits: no VK_QUERY_RESULT_WAIT_BIT and no fence.
    bool read_timestamp_pair(std::uint32_t pair, double& out_ms) const;
    std::unique_ptr<rhi::Buffer> create_buffer(const rhi::BufferDesc& desc) override;
    std::unique_ptr<rhi::Texture> create_texture(const rhi::TextureDesc& desc) override;
    std::unique_ptr<rhi::Pipeline> create_pipeline(const rhi::PipelineDesc& desc) override;
    std::unique_ptr<rhi::RenderTarget>
    create_render_target(const rhi::RenderTargetDesc& desc) override;
    std::unique_ptr<rhi::CommandList> create_command_list() override;
    // RHI 1.16 (issue #683): compute needs the same UPDATE_AFTER_BIND storage-buffer support the
    // clip-record set does, so the capability is that probe's answer.
    [[nodiscard]] bool supports_compute() const override {
        return storage_buffer_capacity_ > 0;
    }
    // RHI 1.17 (ADR-072): a transfer command every Vulkan device has.
    [[nodiscard]] bool supports_buffer_texture_copy() const override {
        return true;
    }
    // RHI 1.35 (issue #1302): the external-texture interop this generation enabled. Empty unless a
    // Windows build found VK_KHR_external_memory_win32/VK_KHR_external_semaphore_win32 at device
    // creation, so every other host reports "nothing" rather than a capability it cannot honour.
    [[nodiscard]] rhi::ExternalTextureCaps external_texture_caps() const override {
        return external_caps_;
    }
    // Imports a shared NT handle (vulkan_external_texture.cpp). Unsupported without the extensions;
    // never a fallback copy.
    std::expected<std::unique_ptr<rhi::ExternalTexture>, rhi::ExternalTextureError>
    import_external_texture(const rhi::ExternalTextureDesc& desc) override;
    // RHI 1.30 (ADR-144): device/driver identity and the persistent pipeline cache blob.
    [[nodiscard]] rhi::DeviceIdentity device_identity() const override;
    bool load_pipeline_cache(std::span<const std::uint8_t> data) override;
    [[nodiscard]] std::vector<std::uint8_t> pipeline_cache_data() const override;
    // RHI 1.18 (issue #684): the limits probed once at device creation (vulkan_instance.cpp).
    [[nodiscard]] rhi::ComputeCapabilities compute_capabilities() const override {
        return compute_caps_;
    }
    std::unique_ptr<rhi::ComputePipeline>
    create_compute_pipeline(const rhi::ComputePipelineDesc& desc) override;
    std::expected<std::unique_ptr<rhi::Swapchain>, rhi::SwapchainError>
    create_swapchain(const rhi::SwapchainDesc& desc) override;
    void wait_idle() override;
    [[nodiscard]] rhi::DeviceMemoryStats memory_statistics() const override;
    [[nodiscard]] rhi::HeapBudgets heap_budgets() const;

    // Per-step `create_texture` timers (issue #697); see TextureCreateTimings.
    mutable TextureTimer texture_timer_;

    // ---- D7 device-loss state -------------------------------------------------------------
    // Losses detected by submit/wait/acquire/present are recorded here; they never throw across
    // the backend seam. Callers see Lost, stop using the device, destroy their RHI objects and
    // call recover().
    [[nodiscard]] rhi::DeviceStatus status() const override {
        return status_;
    }
    std::expected<void, rhi::DeviceRecoveryError> recover() override;

    [[nodiscard]] std::uint32_t epoch() const {
        return epoch_;
    }
    // The physical device this generation runs on, for the device-provenance query a golden run
    // uses to prove it rendered on software (vulkan_device_info.cpp). Invalid after a real device
    // loss, like every other handle; a provenance read happens while the device is Ready.
    [[nodiscard]] VkPhysicalDevice physical_device() const {
        return physical_device_;
    }
    // True when `epoch` is the live generation and the device is healthy: operations on wrappers
    // from an older generation are refused instead of touching dead handles.
    [[nodiscard]] bool usable_epoch(std::uint32_t epoch) const {
        return status_ == rhi::DeviceStatus::Ready && epoch == epoch_;
    }
    // Destructors may pass handles they own back to the driver. After a real loss the device is
    // gone, so those handles are abandoned (the driver reclaims them with the device); a simulated
    // loss keeps the old device alive, so its handles must still be destroyed to stay validation
    // clean.
    // True when a swapchain may ask for oversized ONE_TO_ONE present scaling
    // (vulkan_present_scaling.hpp).
    [[nodiscard]] bool swapchain_maintenance1_enabled() const noexcept {
#if defined(TESSERA_VULKAN_HAS_PRESENT_SURFACE)
        return swapchain_maintenance1_enabled_;
#else
        return false;
#endif
    }
    [[nodiscard]] bool destroyable_epoch(std::uint32_t epoch) const {
        return epoch == epoch_ || (status_ == rhi::DeviceStatus::Lost && simulated_loss_);
    }
    // Per-kind live bytes for memory_statistics(). A release from before a device loss is ignored:
    // the counters restart at zero when the generation changes.
    void account_buffer(std::int64_t delta, std::uint32_t epoch) {
        account(buffer_bytes_, delta, epoch);
    }
    void account_image(std::int64_t delta, std::uint32_t epoch) {
        account(image_bytes_, delta, epoch);
    }
    // Per-category live bytes and high-water mark (RHI 1.14, issue #703). The peak is updated on
    // the way up only, so it survives the free that follows a transient allocation - which is the
    // whole point of recording it: a staging buffer that lives for one upload is invisible to a
    // live-bytes sample taken after the upload.
    void account_category(rhi::MemoryCategory category, std::int64_t delta, std::uint32_t epoch) {
        if (epoch != epoch_) {
            return;
        }
        const auto index = static_cast<std::size_t>(category);
        if (index >= rhi::kMemoryCategoryCount) {
            return;
        }
        std::int64_t& live = category_bytes_[index];
        live = live + delta < 0 ? 0 : live + delta;
        const auto as_unsigned = static_cast<std::uint64_t>(live);
        if (as_unsigned > category_peak_bytes_[index]) {
            category_peak_bytes_[index] = as_unsigned;
        }
    }
    void resource_created() {
        ++live_resources_;
    }
    void resource_destroyed() {
        for (std::size_t n = live_resources_;
             n && !live_resources_.compare_exchange_weak(n, n - 1);) {
        }
    }
    [[nodiscard]] std::size_t live_resources() const {
        return live_resources_.load();
    }

    // Records a loss without Vulkan calls; bumps the epoch so RHI objects go stale. Idempotent.
    void mark_device_lost();

    // Test seam: consumes a pending injected fault; false without TESSERA_VULKAN_TEST_HOOKS.
    bool consume_injected_fault(InjectedDeviceFault fault);

#if defined(TESSERA_VULKAN_TEST_HOOKS)
    void inject_fault_for_testing(InjectedDeviceFault fault) {
        injected_fault_ = fault;
    }
    // Marks the device lost as if the driver reported VK_ERROR_DEVICE_LOST, while keeping the real
    // device alive so the test can release resources and run recovery (which recreates the device).
    void simulate_device_loss_for_testing();
    // Forces the next recover() to report DeviceCreationFailed without consuming a real attempt.
    void fail_next_recovery_for_testing() {
        fail_recovery_for_testing_ = true;
    }
#endif

    // Full-image upload used by Texture::write (dynamic atlases).
    void upload_texture(VulkanTexture& texture, const void* data, std::size_t size);
    // One rectangle of the image (Texture::write_region); the full-image upload is this with the
    // whole extent. Only the region's bytes are staged and copied.
    void upload_texture_region(VulkanTexture& texture, const rhi::TextureRegion& region,
                               const void* data, std::size_t row_pitch);

    // RHI 1.3: the descriptor set that binds `target`'s sampled view with the target's sampler
    // state. Created on the target's first bind_sampled_target and cached on the target (so a
    // steady-state bind allocates nothing); the sampler and the set are released by the target's
    // destructor.
    [[nodiscard]] VkDescriptorSet sampled_descriptor(const VulkanRenderTarget& target);
    // RHI 1.27: the same view in a set for the second-sampled layout (slot-1 bind; same caching
    // contract as sampled_descriptor).
    [[nodiscard]] VkDescriptorSet second_sampled_descriptor(const VulkanRenderTarget& target);
    // One set from `layout` (the primary allocator hardcodes descriptor_set_layout_).
    VkDescriptorSet allocate_descriptor_set_for_layout(const char* what,
                                                       VkDescriptorSetLayout layout,
                                                       VkDescriptorPool& pool);

    // One COMBINED_IMAGE_SAMPLER set from the device's pool list (issue #480). `pool` is the pool
    // the set came from; free it with vkFreeDescriptorSets on that pool. Tries the current pool,
    // then the others (freed sets return space), then grows the list. Throws a named error at
    // kMaxDescriptorPools. Not thread safe, like the pool it replaces.
    VkDescriptorSet allocate_descriptor_set(const char* what, VkDescriptorPool& pool);

    // Hands out recycled command resources (or creates new ones). release_command_resources takes
    // them back; `in_flight` resources are reused only once their fence has signaled.
    CommandResources acquire_command_resources();
    void release_command_resources(const CommandResources& resources, bool in_flight);
    void destroy_command_resource(const CommandResources& resources);

    // Records `record` into its own command buffer and queues it without waiting. `staging`, if
    // any, is kept alive until the GPU has finished with it.
    void submit_upload(const std::function<void(VkCommandBuffer)>& record,
                       std::unique_ptr<rhi::Buffer> staging);

    // Runs `destroy` once every upload submitted so far has finished (immediately if none is
    // pending). Textures use this so an image is never destroyed under an in-flight copy.
    void retire_after_uploads(std::function<void()> destroy);

    // The array layout and its one set, for a command list's bind_texture_array (RHI 1.7, issue
    // #480 part 2). Both are VK_NULL_HANDLE when the device has no texture array.
    [[nodiscard]] VkDescriptorSetLayout texture_array_layout() const {
        return texture_array_layout_;
    }
    [[nodiscard]] VkDescriptorSet texture_array_set() const {
        return texture_array_set_;
    }

    // The sampled-image layout (set 0, RHI 1.35): an imported external texture allocates its one
    // descriptor set from it, exactly as a created texture does.
    [[nodiscard]] VkDescriptorSetLayout sampled_descriptor_layout() const {
        return descriptor_set_layout_;
    }

    // RHI 1.35: the per-frame external-fence edges the next submission consumes.
    [[nodiscard]] VulkanExternalSyncQueue& external_sync() {
        return external_sync_;
    }
    [[nodiscard]] const VulkanExternalSyncQueue& external_sync() const {
        return external_sync_;
    }

    // The storage-buffer layout and its one set, for a command list's bind_storage_buffer (RHI
    // 1.12, ADR-068). Both are VK_NULL_HANDLE when the device reports no storage buffers. The set
    // is rewritten in place (UPDATE_AFTER_BIND), so a frame records no descriptor allocation; the
    // caller re-binds before each draw that needs a different buffer, which the renderer does at a
    // batch boundary.
    [[nodiscard]] VkDescriptorSetLayout storage_buffer_layout() const {
        return storage_buffer_layout_;
    }
    [[nodiscard]] VkDescriptorSet storage_buffer_set() const {
        return storage_buffer_set_;
    }

private:
    void require_ready(const char* what) const;
    void reap_command_resources();
    void destroy_command_resources();
    void create_instance();
    void pick_device();
    void create_device();
    // The GPU-timestamp probe (docs/design/performance.md section 6.1), in
    // vulkan_timestamp_probe.cpp so device creation stays one responsibility per file.
    void probe_timestamp_capability(const VkPhysicalDeviceProperties& properties);
    // RHI 1.18 (vulkan_compute.cpp): fills `compute_caps_` once `storage_buffer_capacity_` is
    // known.
    void probe_compute_capabilities(const VkPhysicalDeviceLimits& limits);
    // RHI 1.28 (vulkan_draw3d.cpp): fills `draw3d_caps_` from the physical device's format
    // features and sample counts.
    void probe_draw3d_capabilities();
    // RHI 1.35 (vulkan_external_texture.cpp): fills `external_caps_` from the interop extensions
    // the device generation enabled and the NV12 format's sampled feature.
    void probe_external_texture_capabilities();
    void create_allocator();
    void create_descriptor_layout();
    // RHI 1.30 (ADR-144): creates the empty pipeline cache for this device generation.
    void create_pipeline_cache();
    // The array layout (RHI 1.7, issue #480 part 2): one COMBINED_IMAGE_SAMPLER binding holding
    // kTextureArrayCapacity descriptors, created only when the device enabled descriptor indexing.
    void create_texture_array_layout();
    void destroy_texture_array();
    // The storage-buffer layout (RHI 1.12, ADR-068): one STORAGE_BUFFER binding in the fragment
    // stage, created only when the device reports a non-zero per-stage storage-buffer limit.
    void create_storage_buffer_layout();
    void destroy_storage_buffer();
    // The second sampled-image layout (RHI 1.27): one COMBINED_IMAGE_SAMPLER binding in the
    // fragment stage, the set a `second_sampled` pipeline declares at kSecondSampledSet. Created
    // with the device (vulkan_sampled_target.cpp); a null layout refuses such pipelines.
    void create_second_sampled_layout();
    void destroy_second_sampled_layout();
    [[nodiscard]] VkDescriptorSetLayout second_sampled_layout() const {
        return second_sampled_layout_;
    }
    // Descriptor pools (issue #480): one pool holds kDescriptorSetsPerPool sets; when it is full
    // the device grows a list instead of failing, up to kMaxDescriptorPools.
    static constexpr std::uint32_t kDescriptorSetsPerPool = 1024;
    static constexpr std::size_t kMaxDescriptorPools = 64;
    // The sampled-image array length the batched 2D shader declares (issue #480 part 2). The issue
    // proposes min(device limit, 32); 32 is also what every Vulkan 1.2 implementation must support
    // for a sampled-image array, so the shader's constant is portable and the device limit only
    // decides whether the feature is enabled at all.
    static constexpr std::uint32_t kTextureArrayCapacity = 32;
    VkDescriptorPool add_descriptor_pool();
    void destroy_descriptor_pools();
    void create_descriptor_pool() {
        add_descriptor_pool();
    }
    void reap_uploads();
    void drain_uploads();
    void destroy_device_objects();
    void reset_lost_bookkeeping();
    void destroy();
    // Resolves the presentation family this device presents through (issue #155): an explicit
    // DeviceDesc::surface wins, `Auto` reads the session environment (Wayland first, then X11) and
    // falls back to the only compiled-in family.
    [[nodiscard]] PresentPlatform resolve_present_platform() const;
    // Probes presentation support for the resolved family on `queue_family`: uses the family's
    // vkGetPhysicalDevice*PresentationSupportKHR where the extension offers one, and starts a
    // short-lived connection only for the Xlib probe (which needs a Display*).
    void probe_present_support(std::uint32_t queue_family);
    [[nodiscard]] bool has_present_support() const noexcept;

    // An upload submitted without waiting. The staging buffer and command resources stay alive
    // until the fence signals; `serial` orders it against deferred destruction.
    struct PendingUpload {
        CommandResources commands;
        std::unique_ptr<rhi::Buffer> staging;
        std::uint64_t serial = 0;
    };
    struct RetiredResource {
        std::function<void()> destroy;
        std::uint64_t serial = 0;
    };
    std::vector<PendingUpload> pending_uploads_;
    std::vector<RetiredResource> retired_;
    std::uint64_t upload_serial_ = 0;

    rhi::DeviceDesc desc_;
    VkInstance instance_ = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT debug_messenger_ = VK_NULL_HANDLE;
    VkPhysicalDevice physical_device_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    VkPipelineCache pipeline_cache_ = VK_NULL_HANDLE;
    std::uint32_t queue_family_ = 0;
    VmaAllocator allocator_ = nullptr;
    // VK_EXT_memory_budget was enabled on this device generation (RHI 1.23 heap budgets).
    bool memory_budget_enabled_ = false;
    VkDescriptorSetLayout descriptor_set_layout_ = VK_NULL_HANDLE;
    // The array layout, created only when descriptor indexing is enabled (RHI 1.7, issue #480 part
    // 2). VK_NULL_HANDLE means the one-set-per-texture path.
    VkDescriptorSetLayout texture_array_layout_ = VK_NULL_HANDLE;
    // The device's one array set, allocated once with the layout and updated by bind_texture_array.
    // A frame records at most one array bind per batch, so one set is enough; the renderer re-binds
    // it whenever the batch's texture set changes.
    VkDescriptorSet texture_array_set_ = VK_NULL_HANDLE;
    VkDescriptorPool texture_array_pool_ = VK_NULL_HANDLE;
    // The storage-buffer layout and its one set (RHI 1.12, ADR-068). VK_NULL_HANDLE means the
    // device reports no storage buffers and the push-constant clip path stays.
    VkDescriptorSetLayout storage_buffer_layout_ = VK_NULL_HANDLE;
    VkDescriptorSet storage_buffer_set_ = VK_NULL_HANDLE;
    VkDescriptorPool storage_buffer_pool_ = VK_NULL_HANDLE;
    // The second sampled-image layout (RHI 1.27), set kSecondSampledSet. Each sampled target owns
    // its set (like the primary image's), so no device-held set: VK_NULL_HANDLE only when layout
    // creation failed, which also answers supports_second_sampled_target() false.
    VkDescriptorSetLayout second_sampled_layout_ = VK_NULL_HANDLE;
    VkDescriptorPool descriptor_pool_ = VK_NULL_HANDLE; // the pool new sets are tried in first
    std::vector<VkDescriptorPool> descriptor_pools_;
    std::vector<CommandResources> free_commands_;
    std::vector<CommandResources> inflight_commands_;
#if defined(TESSERA_VULKAN_HAS_PRESENT_SURFACE)
    bool surface_extensions_enabled_ = false;
    bool swapchain_extension_enabled_ = false;
    // VK_KHR_swapchain_maintenance1 (and the instance extensions it needs) are enabled: a swapchain
    // may ask for oversized ONE_TO_ONE present scaling (vulkan_present_scaling.hpp).
    bool surface_maintenance1_enabled_ = false;
    bool swapchain_maintenance1_enabled_ = false;
    // The family this device presents through (issue #155). `Auto` resolved at creation to the
    // session's family (`WAYLAND_DISPLAY` first, then `DISPLAY`) or to the only compiled-in one.
    PresentPlatform present_platform_ = PresentPlatform::NoPlatform;
    // True when the compiled-in WSI headers exist at all (the instance could enable the surface
    // extensions and the driver advertises KHR_swapchain).
    bool win32_present_supported_ = false;
    bool xlib_present_supported_ = false;
    bool wayland_present_supported_ = false;
    // Android has no per-family probe (VK_KHR_android_surface defines none), so this records the
    // queue-family answer the probe settled on rather than a driver query.
    bool android_present_supported_ = false;
#endif

    rhi::DeviceStatus status_ = rhi::DeviceStatus::Ready;
    std::uint32_t epoch_ = 1;
    std::atomic<std::size_t> live_resources_ = 0; // a pre-warm worker makes pipelines (ADR-145)
    std::shared_mutex pipeline_builds_;           // shared by every build; recover() tries it
    std::int64_t buffer_bytes_ = 0;
    std::int64_t image_bytes_ = 0;
    // Per-category live bytes and peak, indexed by `static_cast<std::size_t>(MemoryCategory)`
    // (RHI 1.14, issue #703). Cleared with the rest of the device generation.
    std::array<std::int64_t, rhi::kMemoryCategoryCount> category_bytes_{};
    std::array<std::uint64_t, rhi::kMemoryCategoryCount> category_peak_bytes_{};
    rhi::GpuTimestampCapability timestamp_capability_{};
    VkQueryPool timestamp_query_pool_ = VK_NULL_HANDLE;
    // dualSrcBlend, probed and enabled in create_device() only when the physical device reports it
    // (RHI 1.5, issue #471). Cleared with the rest of the device generation.
    bool dual_source_blend_ = false;
    // RHI 1.7 (issue #480 part 2): the descriptor-array length this generation enabled, 0 when the
    // device cannot index descriptors. Cleared with the rest of the device generation.
    std::uint32_t texture_array_capacity_ = 0;
    // RHI 1.12 (ADR-068): the per-stage storage-buffer descriptor limit this generation reported, 0
    // when the device cannot bind one. Cleared with the rest of the device generation.
    std::uint32_t storage_buffer_capacity_ = 0;
    // RHI 1.18: the compute limits this generation reported; all zero when compute is unsupported.
    rhi::ComputeCapabilities compute_caps_{};
    // RHI 1.28 (slice 3): what this generation can do for mesh draws, probed in
    // probe_draw3d_capabilities(). Cleared with the rest of the device generation.
    rhi::Draw3dCapabilities draw3d_caps_{};
    // RHI 1.35 (issue #1302): the external-memory/semaphore Win32 extensions this generation
    // enabled. Always false outside a Windows build, so external_texture_caps() stays empty there.
    bool external_memory_win32_enabled_ = false;
    bool external_semaphore_win32_enabled_ = false;
    rhi::ExternalTextureCaps external_caps_{};
    VulkanExternalSyncQueue external_sync_;

    void account(std::int64_t& counter, std::int64_t delta, std::uint32_t epoch) {
        if (epoch == epoch_) {
            counter = counter + delta < 0 ? 0 : counter + delta;
        }
    }
    bool recovery_attempted_ = false;
    bool simulated_loss_ = false;
#if defined(TESSERA_VULKAN_TEST_HOOKS)
    InjectedDeviceFault injected_fault_ = InjectedDeviceFault::NoFault;
    bool fail_recovery_for_testing_ = false;
#endif
};

} // namespace tessera::rendering::vulkan
