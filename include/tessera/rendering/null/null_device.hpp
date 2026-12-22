// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/device.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace tessera::rendering::null {

struct NullDrawRecord {
    rhi::Scissor scissor;
    std::uint32_t vertex_count = 0;
    std::uint32_t first_vertex = 0;
};

// One copy_target_region() request, in recording order. The null backend moves no pixels; the
// record is what structural tests assert (the region and where it was placed).
struct NullTargetRegionCopy {
    rhi::Scissor source_region;
    rhi::Offset2D destination_offset;
    rhi::Extent2D source_extent;
    rhi::Extent2D destination_extent;
};

// One bind_sampled_target() request (RHI 1.3), with the target's identity at bind time. The null
// backend samples nothing; the record is what a structural test asserts.
struct NullSampledTargetBind {
    std::uint32_t slot = 0;
    rhi::Extent2D extent;
    rhi::TextureFormat format = rhi::TextureFormat::R8G8B8A8Unorm;
    std::uint32_t sample_count = 1;
    rhi::Filter filter = rhi::Filter::Linear;
    rhi::AddressMode address = rhi::AddressMode::ClampToEdge;
};

// One bind_storage_buffer() request (RHI 1.12, ADR-068), with the buffer's identity at bind time.
// The null backend reads nothing; the record is what a structural test asserts.
struct NullStorageBufferBind {
    std::uint32_t slot = 0;
    std::size_t size = 0;
};

// One draw_indexed() request (RHI 1.28), as validated. The null backend rasterizes nothing; the
// record is what a structural test asserts (counts, topology and the depth state it drew with).
struct NullIndexedDrawRecord {
    std::uint32_t index_count = 0;
    std::uint32_t first_index = 0;
    std::int32_t vertex_offset = 0;
    rhi::PrimitiveTopology topology = rhi::PrimitiveTopology::TriangleList;
    rhi::DepthState depth;
    bool pass_has_depth = false;
};

// One bind_index_buffer() request (RHI 1.28): the element count a draw_indexed validated against.
struct NullIndexBufferBind {
    rhi::IndexType type = rhi::IndexType::UInt32;
    std::size_t elements = 0;
};

// One copy_buffer_to_texture() request (RHI 1.17, ADR-072), as validated: the region, the effective
// pitch and the buffer's identity. The null backend does move the bytes (its buffers and textures
// keep them), and this record is what a structural test asserts besides.
struct NullBufferTextureCopy {
    rhi::TextureRegion region;
    std::size_t buffer_offset = 0;
    std::size_t buffer_row_pitch = 0;
    std::size_t buffer_size = 0;
    rhi::BufferUsage buffer_usage = rhi::BufferUsage::Staging;
    rhi::Extent2D texture_extent;
    rhi::TextureFormat texture_format = rhi::TextureFormat::R8G8B8A8Unorm;
};

// One transition_resources() request, in recording order (RHI 1.31, ADR-146, issue #1854). The null
// backend applies no barrier; this record is what a structural test asserts.
struct NullResourceStateTransition {
    const rhi::RenderTarget* target = nullptr;
    const rhi::Texture* texture = nullptr;
    const rhi::Buffer* buffer = nullptr;
    rhi::ResourceState before = rhi::ResourceState::Undefined;
    rhi::ResourceState after = rhi::ResourceState::Undefined;
    const rhi::ExternalTexture* external = nullptr;
};

// One bind_external_texture() request (RHI 1.35, issue #1302), as validated. The null backend
// samples nothing; the record is what a structural test asserts (the slot, extent, format and color
// info the import carried).
struct NullExternalTextureBind {
    std::uint32_t slot = 0;
    rhi::Extent2D extent;
    rhi::ExternalTextureFormat format = rhi::ExternalTextureFormat::Bgra8Unorm;
    rhi::YuvColorInfo color;
};

// Device-level external-texture counters (RHI 1.35). The null backend imports nothing, so these are
// the observable answer: a successful import, an acquisition or a release; an import refused
// because the device's caps are empty; and an import that asks to render into the texture (sampled
// only, never a target). The last two are refusals, not silent successes.
struct NullExternalTextureStats {
    std::uint32_t imports = 0;
    std::uint32_t acquires = 0;
    std::uint32_t releases = 0;
    std::uint32_t unsupported_caps_rejections = 0;
    std::uint32_t sampled_only_refusals = 0;
    std::uint64_t last_acquired_fence_value = 0;
    std::uint64_t last_released_fence_value = 0;
};

// Every recorded operation, in command-buffer order. The counters below answer "how many"; this log
// answers "in what order", which is what the composite seam has to pin (attachment -> copy ->
// sample -> composite) and what a counter cannot express.
enum class NullCommandKind : std::uint8_t {
    BeginRenderPass,
    EndRenderPass,
    BindPipeline,
    BindTexture,
    BindSampledTarget,
    BindStorageBuffer,
    Draw,
    // RHI 1.28 indexed draws, recorded only by a device made with `create_null_3d_device`.
    BindIndexBuffer,
    DrawIndexed,
    CopyTargetRegion,
    Blit,
    CopyBufferToTexture,
    // RHI 1.16/1.18 compute, recorded only by a device made with `create_null_compute_device`.
    BindComputePipeline,
    BindComputeBuffer,
    ComputePushConstants,
    Dispatch,
    DispatchIndirect,
    ComputeBarrier,
    CopyBuffer,
    Submit,
    // RHI 1.31 abstract resource-state transitions (ADR-146, issue #1854).
    TransitionResources,
    // RHI 1.35 external texture sampling (issue #1302).
    BindExternalTexture,
};

// One dispatch or dispatch_indirect request, in recording order. For an indirect one the counts are
// read from the buffer's bytes at record time (the null backend executes no shader, so the bytes
// are whatever the test wrote), and `indirect_offset` is where they were read.
struct NullDispatchRecord {
    std::uint32_t x = 0;
    std::uint32_t y = 0;
    std::uint32_t z = 0;
    bool indirect = false;
    std::size_t indirect_offset = 0;
};

struct NullCommandStats {
    std::uint32_t begin_render_passes = 0;
    std::uint32_t end_render_passes = 0;
    std::uint32_t pipeline_binds = 0;
    std::uint32_t vertex_buffer_binds = 0;
    std::uint32_t texture_binds = 0;
    // bind_sampled_target() calls recorded, with one entry each in sampled_targets.
    std::uint32_t sampled_target_binds = 0;
    // bind_storage_buffer() calls recorded, with one entry each in storage_buffer_records (RHI
    // 1.12).
    std::uint32_t storage_buffer_binds = 0;
    std::uint32_t scissor_changes = 0;
    std::uint32_t draws = 0;
    std::uint32_t vertices = 0;
    // blit_target() calls recorded (the null backend resamples nothing; it counts the request).
    std::uint32_t blits = 0;
    // copy_target_region() calls recorded, with one entry each in target_region_copies.
    std::uint32_t region_copies = 0;
    std::vector<NullTargetRegionCopy> target_region_copies;
    // copy_buffer_to_texture() calls recorded, in order (RHI 1.17). An empty region is valid and
    // records nothing.
    std::vector<NullBufferTextureCopy> buffer_texture_copies;
    // Compute (RHI 1.16/1.18): counters, plus one record per dispatch. The null backend runs no
    // shader, so these are what a structural test asserts.
    std::uint32_t compute_pipeline_binds = 0;
    std::uint32_t compute_buffer_binds = 0;
    std::uint32_t compute_barriers = 0;
    std::uint32_t buffer_copies = 0;
    std::vector<NullDispatchRecord> dispatches;
    std::vector<NullSampledTargetBind> sampled_targets;
    std::vector<NullStorageBufferBind> storage_buffer_records;
    // RHI 1.31 abstract resource-state transitions (ADR-146): one entry per requested transition,
    // in recording order, plus the number of non-empty calls.
    std::uint32_t transition_calls = 0;
    std::uint32_t transitions = 0;
    std::vector<NullResourceStateTransition> resource_state_transitions;
    // RHI 1.35 external textures: one bind count and one record per bind in recording order, and
    // the refusals (a slot other than 0, a missing pipeline, or NV12 without the sampling path).
    std::uint32_t external_texture_binds = 0;
    std::uint32_t external_texture_refusals = 0;
    // The distinct external textures the list declared (RHI 1.37), by bind, use or transition.
    std::vector<const rhi::ExternalTexture*> external_textures_used;
    std::vector<NullExternalTextureBind> external_texture_records;
    // Ordered log of everything the list recorded.
    std::vector<NullCommandKind> command_order;
    // Sample count of the most recent begin_render_pass target (1 or 4).
    std::uint32_t last_render_pass_sample_count = 0;
    // One entry per draw, in recording order; `scissor` is the state active at draw time.
    std::vector<NullDrawRecord> draw_records;
    // Draw 3D (RHI 1.28): counters plus one record per indexed draw, recorded only by a device
    // made with `create_null_3d_device`. `last_pass_has_depth` is the most recent pass's depth
    // ownership, the `has_depth` a structural test asserts beside the pipeline's depth state.
    std::uint32_t index_buffer_binds = 0;
    std::uint32_t indexed_draws = 0;
    bool last_pass_has_depth = false;
    std::vector<NullIndexedDrawRecord> indexed_draw_records;
};

// The null backend's imported external texture (RHI 1.35): the validated descriptor plus the
// device's recording counters. It produces no pixels; `acquire`/`release` record the producer
// handshake, and `release` answers the deterministic value a producer waits for (the acquired value
// plus one, or 0 when the import named no fence).
class NullExternalTexture final : public rhi::ExternalTexture {
public:
    NullExternalTexture(rhi::ExternalTextureDesc desc, NullExternalTextureStats& stats)
        : desc_(desc),
          stats_(&stats) {}

    [[nodiscard]] rhi::Extent2D extent() const override {
        return desc_.extent;
    }
    [[nodiscard]] rhi::ExternalTextureFormat format() const override {
        return desc_.format;
    }
    [[nodiscard]] rhi::YuvColorInfo color() const override {
        return desc_.color;
    }
    void acquire(std::uint64_t producer_value) override {
        ++stats_->acquires;
        stats_->last_acquired_fence_value = producer_value;
        last_acquired_ = producer_value;
        acquired_ = true;
    }
    [[nodiscard]] std::uint64_t release() override {
        ++stats_->releases;
        // Match the real backends: no fence or no prior acquire means there is no edge to signal.
        const std::uint64_t value =
            desc_.fence_type == rhi::ExternalFenceType::None || !acquired_ ? 0 : last_acquired_ + 1;
        stats_->last_released_fence_value = value;
        return value;
    }
    [[nodiscard]] const rhi::ExternalTextureDesc& desc() const {
        return desc_;
    }

private:
    rhi::ExternalTextureDesc desc_;
    NullExternalTextureStats* stats_ = nullptr;
    std::uint64_t last_acquired_ = 0;
    bool acquired_ = false;
};

// The null backend's pipeline record: what a creation request asked for, and nothing else, because
// the null backend rasterizes nothing. Both fields are the request as made, so a structural test
// can assert the state a real backend would have had to honour (the blend mode is what RHI 1.5's
// `BlendMode::DualSource` needs, since no pixel exists to inspect).
class NullPipeline final : public rhi::Pipeline {
public:
    explicit NullPipeline(const rhi::PipelineDesc& desc)
        : desc_(desc) {}

    [[nodiscard]] std::uint32_t sample_count() const override {
        return desc_.sample_count;
    }
    [[nodiscard]] rhi::BlendMode blend_mode() const {
        return desc_.blend;
    }
    // True when the pipeline's layout declares a read-only storage buffer (RHI 1.12, ADR-068), so
    // bind_storage_buffer can reject a bind the shader could never read.
    [[nodiscard]] bool declares_storage_buffer() const override {
        return desc_.storage_buffer;
    }
    [[nodiscard]] bool samples_nv12() const override {
        return desc_.nv12_sampled;
    }
    // The depth/cull/winding/topology state (RHI 1.28): what a creation request asked for, so a
    // structural test can assert the state a real backend would have had to honour.
    [[nodiscard]] const rhi::DepthState& depth_state() const {
        return desc_.depth;
    }
    [[nodiscard]] rhi::PrimitiveTopology topology() const {
        return desc_.topology;
    }

private:
    rhi::PipelineDesc desc_;
};

// The null backend's compute pipeline: the validated request, nothing else.
class NullComputePipeline final : public rhi::ComputePipeline {
public:
    NullComputePipeline(std::uint32_t storage_buffer_count, std::uint32_t push_constant_size)
        : storage_buffer_count_(storage_buffer_count),
          push_constant_size_(push_constant_size) {}
    [[nodiscard]] std::uint32_t storage_buffer_count() const {
        return storage_buffer_count_;
    }
    [[nodiscard]] std::uint32_t push_constant_size() const {
        return push_constant_size_;
    }

private:
    std::uint32_t storage_buffer_count_ = 0;
    std::uint32_t push_constant_size_ = 0;
};

class NullCommandList final : public rhi::CommandList {
public:
    // `compute`/`draw3d`/`external` mirror the device's capabilities: a list from a default null
    // device throws from every compute, 3D and external-texture call, exactly like a backend
    // without them.
    explicit NullCommandList(bool compute = false, bool draw3d = false, bool external = false)
        : compute_enabled_(compute),
          external_enabled_(external),
          draw3d_enabled_(draw3d) {}

    void begin_render_pass(const rhi::RenderTarget& target,
                           const rhi::RenderTargetDesc& desc) override;
    void end_render_pass() override;
    void bind_pipeline(const rhi::Pipeline& pipeline) override;
    void bind_vertex_buffer(const rhi::Buffer& buffer) override;
    void bind_texture(std::uint32_t slot, const rhi::Texture& texture) override;
    void bind_texture_array(std::uint32_t slot,
                            const std::vector<const rhi::Texture*>& textures) override;
    void bind_sampled_target(std::uint32_t slot, const rhi::RenderTarget& target) override;
    // RHI 1.35/1.37: validated (capability, slot 0, pipeline, NV12 pairing) and recorded.
    void use_external_texture(const rhi::ExternalTexture& texture) override;
    void bind_external_texture(std::uint32_t slot, const rhi::ExternalTexture& texture) override;
    void bind_storage_buffer(std::uint32_t slot, const rhi::Buffer& buffer) override;
    void set_viewport(const rhi::Viewport& viewport) override;
    void set_scissor(const rhi::Scissor& scissor) override;
    void push_constants(const void* data, std::size_t size) override;
    void draw(std::uint32_t vertex_count, std::uint32_t first_vertex = 0) override;
    // Draw 3D (null_draw3d.cpp). Validated against rules 1-5 like a real backend, then recorded.
    void bind_index_buffer(const rhi::Buffer& buffer, rhi::IndexType type) override;
    void draw_indexed(std::uint32_t index_count, std::uint32_t first_index = 0,
                      std::int32_t vertex_offset = 0) override;
    void copy_target_to_buffer(const rhi::RenderTarget& target, rhi::Buffer& buffer) override;
    void copy_target_region(const rhi::RenderTarget& source, const rhi::Scissor& source_region,
                            const rhi::RenderTarget& destination,
                            rhi::Offset2D destination_offset = {}) override;
    void blit_target(const rhi::RenderTarget& source, const rhi::RenderTarget& destination,
                     rhi::Filter filter) override;
    void copy_buffer_to_texture(const rhi::Buffer& source, rhi::Texture& destination,
                                const rhi::BufferTextureCopy& copy) override;
    // RHI 1.31 (ADR-146): validated with the shared helper and recorded; empty is a no-op.
    void transition_resources(std::span<const rhi::ResourceStateTransition> transitions) override;
    // Compute (null_compute.cpp). Validated like the Vulkan backend, then recorded.
    void bind_compute_pipeline(const rhi::ComputePipeline& pipeline) override;
    void bind_compute_buffer(std::uint32_t slot, const rhi::Buffer& buffer) override;
    void compute_push_constants(const void* data, std::size_t size) override;
    void dispatch(std::uint32_t x, std::uint32_t y, std::uint32_t z) override;
    void dispatch_indirect(const rhi::Buffer& buffer, std::size_t offset) override;
    void compute_barrier() override;
    void copy_buffer(const rhi::Buffer& source, rhi::Buffer& destination,
                     std::size_t size) override;
    void submit() override;
    void submit_async() override;
    [[nodiscard]] bool is_complete() const override;
    [[nodiscard]] bool wait(std::uint64_t timeout_ms) override;

    [[nodiscard]] const NullCommandStats& stats() const {
        return stats_;
    }
    [[nodiscard]] bool submitted() const {
        return submitted_;
    }

private:
    NullCommandStats stats_;
    rhi::Scissor scissor_;
    // Target of the open pass, marked as holding content when the pass closes.
    const rhi::RenderTarget* current_target_ = nullptr;
    // The pipeline bound last, so a bind that needs the pipeline's layout (bind_storage_buffer,
    // RHI 1.12) can reject a bind the shader could never read. Null until bind_pipeline.
    const NullPipeline* current_pipeline_ = nullptr;
    bool compute_enabled_ = false;
    bool external_enabled_ = false;
    // Draw-3D state (RHI 1.28): the bound index buffer's element count and the smallest index it
    // holds (read from its bytes at bind time, since the null backend executes no shader), plus
    // whether a vertex buffer is bound - the two facts draw_indexed validates (rules 3-4).
    bool draw3d_enabled_ = false;
    bool vertex_buffer_bound_ = false;
    bool index_buffer_bound_ = false;
    rhi::IndexType index_type_ = rhi::IndexType::UInt32;
    std::size_t index_elements_ = 0;
    std::uint32_t index_min_ = 0;
    bool pass_has_depth_ = false;
    const NullComputePipeline* compute_pipeline_ = nullptr;
    bool submitted_ = false;
    bool in_pass_ = false;
    std::uint32_t pass_sample_count_ = 1;
};

// Test controls for the null backend's GPU memory-pressure inputs (issue #1790). A null device
// reports zero memory statistics and no heap budgets and never fails allocation by default (the
// existing null contract); a test sets the reported statistics and injects texture-creation
// failures through this handle. Null for any device not created by `create_null_*`.
class NullDeviceControl {
public:
    virtual ~NullDeviceControl() = default;

    // Replaces the value `Device::memory_statistics()` reports next: live bytes, categories and
    // per-heap usage/budget (including the driver-reported heap budget the detector corroborates).
    virtual void set_memory_statistics(const rhi::DeviceMemoryStats& stats) = 0;

    // Makes the next `count` `create_texture` calls throw as an out-of-device-memory failure does.
    // A count of 2 exhausts a cache's evict-and-retry-once (first failure plus retry failure).
    virtual void set_texture_creation_failures(std::uint32_t count) = 0;

    // ADR-145 pipeline cache tests: replaces the device/driver identity this device reports and
    // accepts blobs for, and reports the deterministic counters the null backend records. An
    // accepted load also counts as a create-from-blob, so a round trip is one load; every blob the
    // envelope/identity check refuses (empty, corrupt, truncated, another device/driver/RHI) is a
    // rejection; every non-empty `pipeline_cache_data()` is a serialization.
    virtual void set_device_identity(const rhi::DeviceIdentity& identity) = 0;
    [[nodiscard]] virtual std::size_t pipeline_cache_loads() const = 0;
    [[nodiscard]] virtual std::size_t pipeline_cache_rejections() const = 0;
    [[nodiscard]] virtual std::size_t pipeline_cache_serializations() const = 0;
    // Teardown proof (ADR-145, issue #1860): device-wide waits the caller requested. Cache
    // persistence must drain through its executor and never call `Device::wait_idle()`.
    [[nodiscard]] virtual std::size_t wait_idle_calls() const = 0;
};

[[nodiscard]] NullDeviceControl* null_device_control(rhi::Device& device) noexcept;

// The external-texture counters of any null device (RHI 1.35, issue #1302). Null for a non-null
// device. A default null device reports empty capabilities and counts an import refused as
// unsupported, so the capability-honesty path is testable.
[[nodiscard]] NullExternalTextureStats* null_external_texture_stats(rhi::Device& device) noexcept;

std::unique_ptr<rhi::Device> create_null_device(const rhi::DeviceDesc& desc);

// A null device that also records compute (RHI 1.16/1.18): `supports_compute()` is true, the
// capabilities are a fixed deterministic set, and a command list records every compute call into
// `NullCommandStats`. Opt-in because `create_null_device` must keep answering false, or
// `GpuPathRasterizer::supported` would route null-backed runs to the GPU path.
std::unique_ptr<rhi::Device> create_null_compute_device(const rhi::DeviceDesc& desc);

// A null device that also records draw 3D (RHI 1.28, ADR-099 section 4.3):
// `draw3d_capabilities()` is all-true, depth targets and depth pipelines are accepted, and a
// command list records bind_index_buffer/draw_indexed (and enforces rules 1-5) into
// `NullCommandStats`. Opt-in for the same reason compute is: `create_null_device` keeps
// answering all-false, so existing null-device tests are unchanged. It produces no pixels.
std::unique_ptr<rhi::Device> create_null_3d_device(const rhi::DeviceDesc& desc);

// A null device that reports and records external texture import (RHI 1.35, issue #1302): the caps
// are all-true (including NV12 sampling, which the record stands in for), a valid import returns a
// `NullExternalTexture` that counts acquire/release, and a command list records
// `bind_external_texture`. Opt-in for the same reason compute is: `create_null_device` keeps
// answering "nothing", so a capability probe never routes a default null run down a path it cannot
// execute.
std::unique_ptr<rhi::Device> create_null_external_texture_device(const rhi::DeviceDesc& desc);

} // namespace tessera::rendering::null
