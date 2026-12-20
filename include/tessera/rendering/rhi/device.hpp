// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/device_memory.hpp"
#include "tessera/rendering/rhi/device_status.hpp"
#include "tessera/rendering/rhi/draw3d.hpp"
#include "tessera/rendering/rhi/external_texture.hpp"
#include "tessera/rendering/rhi/pipeline_cache.hpp"
#include "tessera/rendering/rhi/resource_state.hpp"
#include "tessera/rendering/rhi/swapchain.hpp"
#include "tessera/rendering/rhi/texture_region.hpp"
#include "tessera/rendering/rhi/timestamp.hpp"
#include "tessera/rendering/rhi/types.hpp"
#include "tessera/rendering/rhi/version.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <stdexcept>
#include <vector>
namespace tessera::rendering::rhi {
class Buffer {
public:
    virtual ~Buffer() = default;
    [[nodiscard]] virtual std::size_t size() const = 0;
    // Both throw std::out_of_range when [offset, offset + size) does not lie inside the buffer,
    // and std::runtime_error if the memory cannot be mapped.
    virtual void write(const void* data, std::size_t size, std::size_t offset = 0) = 0;
    virtual void read(void* data, std::size_t size, std::size_t offset = 0) const = 0;
};
class Texture {
public:
    virtual ~Texture() = default;
    [[nodiscard]] virtual Extent2D extent() const = 0;
    [[nodiscard]] virtual TextureFormat format() const = 0;
    // 1 or 4 (MSAA storage resource); multisampled textures cannot be sampled by the 2D pipeline.
    [[nodiscard]] virtual std::uint32_t sample_count() const {
        return 1;
    }
    // Mip levels the texture was created with (RHI 1.6); 1 unless `TextureDesc::levels` asked more.
    [[nodiscard]] virtual std::uint32_t levels() const {
        return 1;
    }
    // Uploads one tightly packed image (offset 0, extent.width * extent.height * bytes-per-pixel).
    // Dynamic atlas updates use this instead of recreating the GPU resource. Only valid for
    // sample_count == 1.
    virtual void write(const void* data, std::size_t size) = 0;
    // Uploads one rectangle (RHI 1.9). `data` points at the region's first texel; `row_pitch` is
    // the byte distance between two source rows (0 = tightly packed). Validation is
    // `checked_region_pitch` (texture_region.hpp): a region outside the extent throws
    // std::out_of_range, a short pitch or a null `data` std::invalid_argument, an empty region
    // writes nothing. Only for sample_count == 1 and levels == 1, like `write`. Pure virtual
    // because a backend that cannot honour it would silently re-upload everything.
    virtual void write_region(const TextureRegion& region, const void* data,
                              std::size_t row_pitch) = 0;
};
class Pipeline {
public:
    virtual ~Pipeline() = default;
    // Sample count the pipeline was created for; it must equal the target's sample count.
    [[nodiscard]] virtual std::uint32_t sample_count() const {
        return 1;
    }
    // True when the pipeline's layout declares the read-only storage buffer set
    // (`PipelineDesc::storage_buffer`, RHI 1.12, ADR-068), so a caller binding a storage buffer
    // asks this first: binding one it does not declare is an error, not a no-op.
    [[nodiscard]] virtual bool declares_storage_buffer() const {
        return false;
    }
};
// A compiled compute pipeline plus the one descriptor set its buffers are bound through (RHI 1.16).
class ComputePipeline {
public:
    virtual ~ComputePipeline() = default;
    [[nodiscard]] virtual std::uint32_t storage_buffer_count() const = 0;
};
class RenderTarget {
public:
    virtual ~RenderTarget() = default;
    [[nodiscard]] virtual Extent2D extent() const = 0;
    [[nodiscard]] virtual TextureFormat format() const = 0;
    // 1 or 4. A 4x target owns a multisample render image plus a 1-sample resolve image; readback
    // and sampling observe the resolved image.
    [[nodiscard]] virtual std::uint32_t sample_count() const {
        return 1;
    }

    // True for swapchain images, which must end in PRESENT_SRC instead of a transfer layout.
    [[nodiscard]] virtual bool presentable() const {
        return false;
    }

    // Sampler state the target is read with when `CommandList::bind_sampled_target` binds it as a
    // texture (RHI 1.3). A target is created with it (`RenderTargetDesc::filter`/`address`), so the
    // bind itself allocates nothing; the defaults are linear filtering with clamp-to-edge
    // addressing. Every backend reports the state its target was created with.
    [[nodiscard]] virtual Filter filter() const {
        return Filter::Linear;
    }
    [[nodiscard]] virtual AddressMode address() const {
        return AddressMode::ClampToEdge;
    }

    // True when the target owns a depth attachment (`RenderTargetDesc::depth_attachment`, RHI
    // 1.28): the pass drawn into it may bind a pipeline with depth test/write (rule 2). Depth is
    // created and owned with the target, never sampled in V1, and cleared to `depth_clear`.
    [[nodiscard]] virtual bool has_depth() const {
        return false;
    }
};

class CommandList {
public:
    virtual ~CommandList() = default;

    virtual void begin_render_pass(const RenderTarget& target, const RenderTargetDesc& desc) = 0;
    virtual void end_render_pass() = 0;
    virtual void bind_pipeline(const Pipeline& pipeline) = 0;
    virtual void bind_vertex_buffer(const Buffer& buffer) = 0;
    virtual void bind_texture(std::uint32_t slot, const Texture& texture) = 0;

    // Binds `textures` as one array of sampled images at descriptor `slot`, so a shader can index
    // them from a per-vertex value instead of one descriptor set per texture (RHI 1.7, issue #480
    // part 2). This is the seam that lets the batched renderer keep one draw when consecutive quads
    // sample different textures.
    //
    // Contract: `textures.size() <= Device::texture_array_capacity()` (else throws); empty is a
    // no-op; every texture is 1-sample from this device, the array is a snapshot (rebind when the
    // set changes); a pipeline declaring a sampled-image array at `slot` is bound; a backend
    // without the capability throws std::runtime_error.
    virtual void bind_texture_array(std::uint32_t /*slot*/,
                                    const std::vector<const Texture*>& /*textures*/) {
        throw std::runtime_error("bind_texture_array: this backend has no texture array "
                                 "(texture_array_capacity() is 0)");
    }

    // Binds an imported external texture at the sampled-image slot of the bound pipeline (RHI 1.35,
    // issue #1302), read with the sampler state the import chose. An external texture is sampled
    // only: it is not a `Texture` and not a `RenderTarget`, so no call here can upload into it or
    // open a render pass on it. Slot 0 is the one sampled-image slot this layout declares, as for
    // `bind_texture`; another slot is `std::invalid_argument`. A backend without the capability
    // throws `std::runtime_error`; an NV12 texture throws when `nv12_sampling` is false. Record it
    // outside a render pass, after `bind_pipeline`.
    virtual void bind_external_texture(std::uint32_t /*slot*/, const ExternalTexture& /*texture*/) {
        throw std::runtime_error("bind_external_texture: this backend has no external textures "
                                 "(external_texture_caps() is empty)");
    }

    // Binds `buffer` as a read-only storage buffer at descriptor `slot` (RHI 1.12, ADR-068): the
    // seam `clip-path` needs, a record list whose length a push constant cannot hold. Contract:
    // `BufferUsage::Storage`, non-empty (else std::invalid_argument); a pipeline declaring the
    // storage set at `slot` bound (else std::logic_error; Vulkan and null use set 1); a backend
    // without the capability throws std::runtime_error. Contents are read at draw time, so the
    // buffer must not be rewritten while a reading submission is in flight.
    virtual void bind_storage_buffer(std::uint32_t /*slot*/, const Buffer& /*buffer*/) {
        throw std::runtime_error("bind_storage_buffer: this backend has no storage buffers "
                                 "(supports_storage_buffers() is false)");
    }

    // Binds `target` as a texture at descriptor `slot`, so a shader can read pixels a render target
    // already holds (RHI 1.3, the sampled half of the isolated-layer seam; the glass composite
    // draws with it: docs/design/gpu/offscreen-layers.md section 5.3, issue #254).
    //
    // Contract (rhi.md section 5.1 has the full rationale):
    //  - `target` is non-presentable and holds rendered content (a pass, `copy_target_region` or
    //    `blit_target`); a 4x target is read through its resolved image.
    //  - The sampler state is the target's own (`filter()`/`address()`), fixed at creation.
    //  - Record it outside a render pass: the backend records the layout transition here, so
    //    sampling the target of the open pass is not expressible. Break the pass, copy, bind, then
    //    open the pass that reads the copy.
    //  - A pipeline must be bound (it may be bound before `begin_render_pass`), and its layout must
    //    declare a combined image sampler at `slot`, like `bind_texture`. `resume_pass()` rebinds
    //    the renderer's own pipeline, so rebind the sampling pipeline after it.
    //  - Slot 1 (RHI 1.27) is the second sampled image of a `PipelineDesc::second_sampled`
    //    pipeline, bound in set `kSecondSampledSet`; the binds are independent, and a backend or
    //    pipeline without the second set rejects slot 1 with `std::invalid_argument`.
    //  - The target stays shader-readable until something writes it again; backends track the
    //    layout and the RHI exposes none.
    //  - Violations throw `std::invalid_argument` (presentable target, target without content) or
    //    `std::logic_error` (inside a render pass), never silently ignored.
    virtual void bind_sampled_target(std::uint32_t slot, const RenderTarget& target) = 0;
    virtual void set_viewport(const Viewport& viewport) = 0;
    virtual void set_scissor(const Scissor& scissor) = 0;
    virtual void push_constants(const void* data, std::size_t size) = 0;
    virtual void draw(std::uint32_t vertex_count, std::uint32_t first_vertex = 0) = 0;

    // --- Draw 3D (RHI 1.28, ADR-099 section 4.3): mesh draws through an index buffer ----------
    // Binds `buffer` as the index source of the draws that follow. Contract (rules 3-4, rejected
    // with std::invalid_argument before device support is consulted):
    //  - `buffer` was created with `BufferUsage::Index` by this device and its size is a multiple
    //    of the index size (`index_type_bytes(type)`); the element count is size / index size.
    //  - `UInt32` needs `draw3d_capabilities().uint32_indices`.
    //  - A backend without `indexed_draw` throws std::runtime_error; callers ask the capability.
    virtual void bind_index_buffer(const Buffer& /*buffer*/, IndexType /*type*/) {
        throw std::runtime_error("bind_index_buffer: this backend has no indexed draw "
                                 "(draw3d_capabilities().indexed_draw is false)");
    }
    // Draws `index_count` indices from `first_index`, added to `vertex_offset`. Contract:
    //  - An index buffer is bound, `first_index + index_count` lies within it
    //    (`indexed_draw_fits`), and a `LineList` pipeline needs an even `index_count`.
    //  - A vertex buffer is bound, and `vertex_offset` (added to every index) never addresses
    //    below vertex 0 (`valid_vertex_offset` over the buffer's smallest index).
    //  - A depth pipeline needs a pass target with depth (`depth_state_fits_pass`).
    virtual void draw_indexed(std::uint32_t /*index_count*/, std::uint32_t /*first_index*/ = 0,
                              std::int32_t /*vertex_offset*/ = 0) {
        throw std::runtime_error("draw_indexed: this backend has no indexed draw "
                                 "(draw3d_capabilities().indexed_draw is false)");
    }

    virtual void copy_target_to_buffer(const RenderTarget& target, Buffer& buffer) = 0;

    // Copies `source_region` of `source` into `destination` at `destination_offset`, 1:1 (no
    // scaling or filtering): the isolated-layer seam of docs/design/gpu/offscreen-layers.md (#244
    // backdrop blur, #227 layer isolation). Both targets are 1-sample, the same format, and
    // different; `source` has rendered content and no open pass. Swapchain images (RHI 1.25,
    // ADR-083): `destination` may be an acquired image when its swapchain reports
    // supports_copy_present() (the submission then carries the acquire wait and the present
    // semaphore, as after blit_target), and `source` may be one with content when it reports
    // supports_present_readback() (the read is ordered after the acquire). An offscreen
    // `destination` is left readable as end_render_pass() leaves a target. Regions outside either
    // extent throw std::invalid_argument, never clip; no caller-visible barrier exists.
    virtual void copy_target_region(const RenderTarget& source, const Scissor& source_region,
                                    const RenderTarget& destination,
                                    Offset2D destination_offset = {}) = 0;

    // RHI 1.25 (ADR-083): each of `regions` to the same position, under copy_target_region's
    // preconditions, as one operation (one set of transitions; the damage-only composite). The
    // default loops copy_target_region, which a presentable-destination backend overrides.
    virtual void copy_target_regions(const RenderTarget& source, std::span<const Scissor> regions,
                                     const RenderTarget& destination) {
        for (const Scissor& region : regions) {
            copy_target_region(source, region, destination, Offset2D{region.x, region.y});
        }
    }

    // Resamples `source` into `destination`, stretching to cover the destination's whole extent
    // with `filter`. This is the seam that lets a frame render into a smaller target and present it
    // at the window's physical size (adaptive render scale, docs/design/performance.md section 6).
    // `source` must be a rendered, non-presentable target; `destination` may be a swapchain image,
    // in which case the submission that records the blit also carries the acquire wait and the
    // present semaphore exactly like a render pass into that image would. Both targets must be
    // 1-sample and format-compatible (the same format in practice). A backend without a filtered
    // blit throws here; consumers that present through a swapchain ask
    // Swapchain::supports_scaled_present() first, so that call never reaches a frame.
    virtual void blit_target(const RenderTarget& source, const RenderTarget& destination,
                             Filter filter) = 0;

    // --- Compute (RHI 1.16, issue #683) ---------------------------------------------------------
    // Compute work is recorded outside a render pass, in the same list and submission as the
    // render passes around it. Every call below throws std::runtime_error on a backend whose
    // `Device::supports_compute()` is false; callers ask the capability first.
    //
    // Binds `pipeline` for the dispatches that follow. The pipeline must outlive the submission.
    virtual void bind_compute_pipeline(const ComputePipeline& /*pipeline*/) {
        throw std::runtime_error("bind_compute_pipeline: this backend has no compute");
    }
    // Binds `buffer` (a non-empty `BufferUsage::Storage` buffer of this device) at `slot` below the
    // pipeline's storage_buffer_count; violations throw std::invalid_argument. The descriptor set
    // belongs to the pipeline object, so one submission binds a pipeline's buffers once (different
    // buffers per dispatch need two pipeline objects, or one buffer and a push-constant offset).
    virtual void bind_compute_buffer(std::uint32_t /*slot*/, const Buffer& /*buffer*/) {
        throw std::runtime_error("bind_compute_buffer: this backend has no compute");
    }
    virtual void compute_push_constants(const void* /*data*/, std::size_t /*size*/) {
        throw std::runtime_error("compute_push_constants: this backend has no compute");
    }
    // Runs `x * y * z` workgroups. Each count must be non-zero and within the device's limit
    // (65535 on every device this RHI targets); a zero or larger count throws
    // std::invalid_argument.
    // RHI 1.18: like `dispatch`, with the three uint32 counts read from `buffer` at `offset` when
    // the GPU executes it, so an earlier pass sizes the work. The buffer must be
    // `BufferUsage::Storage`, the offset a multiple of 4 with 12 bytes in range (else
    // std::invalid_argument), and `compute_capabilities().indirect_dispatch` true. Order it after
    // the writer with a barrier.
    virtual void dispatch_indirect(const Buffer& /*buffer*/, std::size_t /*offset*/) {
        throw std::runtime_error("dispatch_indirect: this backend has no compute");
    }
    virtual void dispatch(std::uint32_t /*x*/, std::uint32_t /*y*/, std::uint32_t /*z*/) {
        throw std::runtime_error("dispatch: this backend has no compute");
    }
    // Makes every storage-buffer write recorded so far visible to the dispatches (and indirect
    // argument reads) recorded after it. A dispatch that reads what an earlier one wrote needs one.
    virtual void compute_barrier() {
        throw std::runtime_error("compute_barrier: this backend has no compute");
    }
    // Copies `size` bytes from `source` to `destination` at offset 0, ordered after the compute
    // work recorded before it. Both buffers belong to this device; the destination is usually a
    // `Readback` buffer (the way a `gpu_read_write` buffer is read on the CPU).
    virtual void copy_buffer(const Buffer& /*source*/, Buffer& /*destination*/,
                             std::size_t /*size*/) {
        throw std::runtime_error("copy_buffer: this backend has no compute");
    }

    // Copies buffer bytes into `copy.region` of `destination` (RHI 1.17, ADR-072): compute output
    // to a texture a draw samples, no CPU round trip. `source`: Staging or Storage buffer;
    // `destination`: 1 sample, 1 level; bytes are the texture's own layout. Ordered after earlier
    // compute; outside a render pass. Validation: `checked_buffer_texture_copy`; rhi.md 5.7.
    virtual void copy_buffer_to_texture(const Buffer& /*source*/, Texture& /*destination*/,
                                        const BufferTextureCopy& /*copy*/) {
        throw std::runtime_error("copy_buffer_to_texture: supports_buffer_texture_copy() is false");
    }

    // RHI 1.31 (ADR-146, issue #1854): batched abstract resource-state transitions, recorded
    // outside a render pass. Exactly one resource per entry and a defined after state; before ==
    // after is a no-op. Backends lower the batch to native barriers (or track it where the API has
    // no explicit barrier). The default throws for a non-empty batch.
    virtual void transition_resources(std::span<const ResourceStateTransition> transitions) {
        if (!transitions.empty()) {
            throw std::runtime_error(
                "transition_resources: this backend has no abstract resource transitions");
        }
    }

    // Synchronous submit: returns once the GPU has finished. For offscreen rendering, readback
    // and tests only; frame code on the UI thread uses submit_async().
    virtual void submit() = 0;

    // Queues the list and returns without waiting. The caller must keep every resource the list
    // references (buffers, textures, pipelines, targets) alive until is_complete() or wait()
    // reports completion. Destroying the list earlier is safe: the device recycles its command
    // resources only after the GPU is done with them.
    virtual void submit_async() = 0;

    // Non-blocking poll. False until the list has been submitted and the GPU has finished it.
    [[nodiscard]] virtual bool is_complete() const = 0;

    // Waits at most `timeout_ms` for completion; returns whether the list is complete. A zero
    // timeout polls.
    [[nodiscard]] virtual bool wait(std::uint64_t timeout_ms) = 0;

    // --- GPU timestamps (optional; docs/design/performance.md section 6.1) ---------------------
    // Arm before the first command; false means no usable timestamps, so the CPU sample stays. The
    // caller may reuse `slot` only after the previous submission on it completed (is_complete()).
    virtual bool begin_gpu_timestamps(std::uint32_t /*slot*/) {
        return false;
    }

    // Completed frame interval (ms), read after is_complete(); false when absent/unusable.
    virtual bool gpu_frame_time_ms(double& /*out_ms*/) const {
        return false;
    }
    // Per-pass pairs (RHI 1.34, ADR-146 landing 6, #1854); false means CPU timings stay.
    virtual bool begin_gpu_pass_timestamps(std::uint32_t /*slot*/, std::uint32_t /*pass_count*/) {
        return false;
    }
    // Writes pass begin/end at the recording position; a no-op unless armed. Never waits.
    virtual void write_gpu_pass_timestamp(std::uint32_t /*pass*/, bool /*begin*/) {}
    // Completed pass interval (ms), read after is_complete(); false when absent/unusable.
    virtual bool gpu_pass_time_ms(std::uint32_t /*pass*/, double& /*out_ms*/) const {
        return false;
    }
};

// Static and runtime capabilities (ADR-049); backends declare the implemented major with a
// static_assert and report kRhiVersion here. Not `DeviceCapabilities`: <wingdi.h> macros that word.
struct RhiCapabilities {
    Backend backend = Backend::Null;
    std::uint32_t rhi_version = kRhiVersion;
    GpuTimestampCapability timestamps{};
};

class Device {
public:
    virtual ~Device() = default;

    [[nodiscard]] virtual Backend backend() const = 0;

    // Capabilities this backend reports (rhi::kRhiVersion implemented, timestamp probe, etc.).
    [[nodiscard]] virtual RhiCapabilities capabilities() const {
        return RhiCapabilities{backend(), kRhiVersion, timestamp_capability()};
    }
    virtual std::unique_ptr<Buffer> create_buffer(const BufferDesc& desc) = 0;
    virtual std::unique_ptr<Texture> create_texture(const TextureDesc& desc) = 0;
    virtual std::unique_ptr<Pipeline> create_pipeline(const PipelineDesc& desc) = 0;
    virtual std::unique_ptr<RenderTarget> create_render_target(const RenderTargetDesc& desc) = 0;
    virtual std::unique_ptr<CommandList> create_command_list() = 0;

    // RHI 1.16 (issue #683): compute pipelines, read/write storage buffers and the dispatch calls
    // on `CommandList`. The only authority on the capability; false means `create_compute_pipeline`
    // throws std::runtime_error and a caller keeps its CPU path.
    [[nodiscard]] virtual bool supports_compute() const {
        return false;
    }
    // RHI 1.18: the limits compute shaders are written against; all zero/false without compute.
    [[nodiscard]] virtual ComputeCapabilities compute_capabilities() const {
        return {};
    }
    virtual std::unique_ptr<ComputePipeline> create_compute_pipeline(const ComputePipelineDesc&) {
        throw std::runtime_error("create_compute_pipeline: this backend has no compute "
                                 "(supports_compute() is false)");
    }
    // RHI 1.17 (ADR-072): true when `CommandList::copy_buffer_to_texture` works on this device.
    [[nodiscard]] virtual bool supports_buffer_texture_copy() const {
        return false;
    }

    // RHI 1.35 (issue #1302): external texture import. `external_texture_caps()` is the only
    // authority on the handle types and formats this device imports; when it says no,
    // `import_external_texture` answers `Unsupported` and the caller keeps its CPU-copy path. There
    // is no fallback copy inside an import (the issue's acceptance rule). The default reports
    // nothing, so a backend written before 1.35 compiles and behaves unchanged.
    [[nodiscard]] virtual ExternalTextureCaps external_texture_caps() const {
        return {};
    }
    // Imports `desc`'s producer handle for sampling. The descriptor's shape is validated first
    // (`valid_external_texture_desc`), then `usage` (an imported texture is never a render target),
    // then the capability. A malformed descriptor is `InvalidArgument`, a write request
    // `SampledOnly`, a missing capability `Unsupported`, and a handle the platform rejects
    // `Backend`; a lost device is `DeviceLost`. The returned object owns the import; the producer
    // keeps its own handle reference for the import's lifetime.
    [[nodiscard]] virtual std::expected<std::unique_ptr<ExternalTexture>, ExternalTextureError>
    import_external_texture(const ExternalTextureDesc& /*desc*/) {
        return std::unexpected(ExternalTextureError::Unsupported);
    }
    // RHI 1.30 (ADR-144): persistent pipeline cache blob. `device_identity()` names the
    // device/driver generation; a blob for another identity or a corrupt one is dropped.
    [[nodiscard]] virtual DeviceIdentity device_identity() const {
        return {};
    }
    virtual bool load_pipeline_cache(std::span<const std::uint8_t>) {
        return false;
    }
    [[nodiscard]] virtual std::vector<std::uint8_t> pipeline_cache_data() const {
        return {};
    }

    // Creates a presentation swapchain. Invalid descriptors (image_count < 2) and backends
    // without a surface path report NotSupported rather than throwing or returning nullptr.
    [[nodiscard]] virtual std::expected<std::unique_ptr<Swapchain>, SwapchainError>
    create_swapchain(const SwapchainDesc& desc) = 0;

    virtual void wait_idle() = 0;

    // Snapshot of the allocator's totals. Cheap (no GPU work) but not free: sample at checkpoints,
    // not per frame.
    [[nodiscard]] virtual DeviceMemoryStats memory_statistics() const {
        return {};
    }

    // True when `sample_count` (1 or 4) works for `format` as a color target; unsupported requests
    // throw at creation (never a silent fallback to 1). Default: 1 only.
    [[nodiscard]] virtual bool supports_sample_count(TextureFormat /*format*/,
                                                     std::uint32_t sample_count) const {
        return sample_count == 1;
    }

    // The only authority on each capability below; consumers never infer one from the backend
    // name. `supports_dual_source_blend` (RHI 1.5, #471): false throws at creation and the caller
    // takes grayscale coverage. Pure virtual so every backend answers.
    [[nodiscard]] virtual bool supports_dual_source_blend() const = 0;

    // RHI 1.6 (#491): `create_texture` can build a mip chain for `format`. False throws; the caller
    // samples the single level. Pure virtual so every backend answers.
    [[nodiscard]] virtual bool supports_texture_mipmaps(TextureFormat format) const = 0;

    // RHI 1.7 (#480 part 2): images one `bind_texture_array` can bind, also the largest shader
    // index. 0 is the one-set-per-texture path; the default is that documented fallback.
    [[nodiscard]] virtual std::uint32_t texture_array_capacity() const {
        return 0;
    }

    // RHI 1.12 (ADR-068): can bind a read-only storage buffer. False throws for a
    // `storage_buffer` pipeline; the caller keeps the push-constant path. Pure virtual.
    [[nodiscard]] virtual bool supports_storage_buffers() const = 0;

    // RHI 1.27: true when slot 1 (`bind_sampled_target` against a `second_sampled` pipeline)
    // can bind - the two-image composite `mix-blend-mode` needs. The only authority; the default
    // is false (pre-1.27 doubles composite blends as `normal`, counted). Vulkan answers true.
    [[nodiscard]] virtual bool supports_second_sampled_target() const {
        return false;
    }

    // RHI 1.28 (ADR-099 section 4.2): what this device can do for mesh draws. The only authority -
    // a caller never infers 3D support from the backend name. All-false keeps every 2D path (the
    // viewer shows its labelled placeholder) and the new requests are refused: with
    // `depth_attachment` false, a depth target or a depth pipeline throws std::runtime_error at
    // creation. The default is all-false, so a backend written before 1.28 changes nothing.
    [[nodiscard]] virtual Draw3dCapabilities draw3d_capabilities() const {
        return {};
    }

    // RHI 1.20 (ADR-076): true when the shipped batched2d program evaluates a gradient per pixel
    // (`gpu::gradient::kGradientMode` quads), so one gradient layer draws as one quad. Its own bit
    // (it implies `supports_storage_buffers()`): a backend whose program lacks the branch answers
    // false and keeps the banded fallback. The only authority; default false.
    [[nodiscard]] virtual bool supports_analytic_gradients() const {
        return false;
    }

    // The GPU-timestamp probe (performance.md 6.1): the only authority on a GPU frame-time sample.
    // Default is the CPU fallback every backend without timestamp queries keeps.
    [[nodiscard]] virtual GpuTimestampCapability timestamp_capability() const {
        return {};
    }

    // Current health. Losses are detected by the backend on submit/acquire/present/fence waits and
    // are recorded here; a caller that sees `Lost` must stop using the device and recover.
    [[nodiscard]] virtual DeviceStatus status() const {
        return DeviceStatus::Ready;
    }

    // Bounded, one-shot recovery of a lost device (device + backend-owned state only; caller-owned
    // RHI objects are invalid and must be recreated by the caller). Returns a value, never throws.
    // On success `status()` is Ready and the caller recreates its resources and swapchain. On
    // failure the device stays Lost. Non-Vulkan backends report NotSupported.
    [[nodiscard]] virtual std::expected<void, DeviceRecoveryError> recover() {
        return std::unexpected(DeviceRecoveryError::NotSupported);
    }

    // RHI 1.29 (issue #1790), the layer-0 allocation-failure seam: a framework cache records a
    // terminal allocation failure here after its evict-and-retry-once also failed, and
    // `take_allocation_failure()` returns and clears the value for the host to forward. Any thread.
    void report_allocation_failure() noexcept {
        allocation_failure_.store(static_cast<std::uint8_t>(AllocationFailure::RetryExhausted),
                                  std::memory_order_release);
    }
    [[nodiscard]] AllocationFailure take_allocation_failure() noexcept {
        return allocation_failure_.exchange(0, std::memory_order_acq_rel) != 0
                   ? AllocationFailure::RetryExhausted
                   : AllocationFailure::None;
    }

private:
    std::atomic<std::uint8_t> allocation_failure_{0};
};

} // namespace tessera::rendering::rhi
