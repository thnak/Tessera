// SPDX-License-Identifier: MIT

#pragma once

// This and the sibling webgpu_*.cpp files compile only under Emscripten (the wasm-webgpu preset,
// emdawnwebgpu port pinned through tools/emsdk-version.txt) or with TESSERA_BUILD_WEBGPU and a
// native webgpu.h. See docs/design/gpu/webgpu-backend.md for what is verified.

#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/webgpu/error_log.hpp"
#include "tessera/rendering/webgpu/shader_registry.hpp"
#include "tessera/rendering/webgpu/webgpu_mapping.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>
#include <webgpu/webgpu.h>

namespace tessera::rendering::webgpu {

// WebGPU device and queue are created asynchronously by the browser host (adapter and device
// requests resolve in later event-loop turns), so the host owns that dance and hands over ready
// handles. The context keeps them alive for every resource the device creates.
struct WebGpuContext {
    WGPUDevice device = nullptr;
    WGPUQueue queue = nullptr;
    // Keyed by `PipelineDesc::shader_id`; starts with the built-in programs.
    ShaderRegistry shaders = builtin_shader_registry();
    bool lost = false;
    // Filled by ErrorScopeGuard pops (webgpu_error_scope.hpp); read through gpu_errors().
    GpuErrorLog errors;
    // Mip chain generation (RHI 1.6, issue #510): one downsample pipeline per render-target
    // format and the linear sampler every level is read with, created on first use.
    struct MipPipeline {
        WGPUTextureFormat format;
        WGPURenderPipeline pipeline;
    };
    std::vector<MipPipeline> mip_pipelines;
    WGPUSampler mip_sampler = nullptr;

    WebGpuContext() = default;
    WebGpuContext(const WebGpuContext&) = delete;
    WebGpuContext& operator=(const WebGpuContext&) = delete;
    ~WebGpuContext();
};

// Enum conversions: switches over the pure mapping enums (webgpu.h numbering is not relied on).
[[nodiscard]] WGPUTextureFormat to_wgpu(WgpuTextureFormat format);
[[nodiscard]] WGPUVertexFormat to_wgpu(WgpuVertexFormat format);
[[nodiscard]] WGPUBlendFactor to_wgpu(WgpuBlendFactor factor);
[[nodiscard]] WGPULoadOp to_wgpu(WgpuLoadOp op);
[[nodiscard]] WGPUStoreOp to_wgpu(WgpuStoreOp op);
[[nodiscard]] WGPUFilterMode to_wgpu(WgpuFilterMode mode);
[[nodiscard]] WGPUAddressMode to_wgpu(WgpuAddressMode mode);

[[nodiscard]] inline WGPUStringView wgpu_string(std::string_view text) {
    return WGPUStringView{text.data(), text.size()};
}

class WebGpuBuffer final : public rhi::Buffer {
public:
    WebGpuBuffer(std::shared_ptr<WebGpuContext> context, const rhi::BufferDesc& desc);
    ~WebGpuBuffer() override;

    [[nodiscard]] std::size_t size() const override {
        return size_;
    }
    void write(const void* data, std::size_t size, std::size_t offset) override;
    // Browsers cannot map synchronously; readback goes through an async map the caller polls
    // (not in this slice). Throws std::runtime_error.
    void read(void* data, std::size_t size, std::size_t offset) const override;

    [[nodiscard]] WGPUBuffer handle() const {
        return buffer_;
    }
    // What the buffer was created for; compute validates a Storage buffer the way Vulkan and null
    // do.
    [[nodiscard]] rhi::BufferUsage usage() const {
        return usage_;
    }

private:
    std::shared_ptr<WebGpuContext> context_;
    WGPUBuffer buffer_ = nullptr;
    std::size_t size_ = 0;
    rhi::BufferUsage usage_ = rhi::BufferUsage::Vertex;
};

// Builds levels 1..levels-1 of `texture` from level 0 with one render pass per level and submits
// them. Level 0 must already be written. Throws std::runtime_error if the pipeline cannot be made.
void generate_mip_chain(WebGpuContext& context, WGPUTexture texture, rhi::TextureFormat format,
                        std::uint32_t levels);

class WebGpuTexture final : public rhi::Texture {
public:
    WebGpuTexture(std::shared_ptr<WebGpuContext> context, const rhi::TextureDesc& desc);
    ~WebGpuTexture() override;

    [[nodiscard]] rhi::Extent2D extent() const override {
        return desc_.extent;
    }
    [[nodiscard]] rhi::TextureFormat format() const override {
        return desc_.format;
    }
    [[nodiscard]] std::uint32_t sample_count() const override {
        return desc_.sample_count;
    }
    [[nodiscard]] std::uint32_t levels() const override {
        return desc_.levels;
    }
    void write(const void* data, std::size_t size) override;
    void write_region(const rhi::TextureRegion& region, const void* data,
                      std::size_t row_pitch) override;

    [[nodiscard]] WGPUTexture handle() const {
        return texture_;
    }
    [[nodiscard]] WGPUTextureView view() const {
        return view_;
    }
    [[nodiscard]] WGPUSampler sampler() const {
        return sampler_;
    }

private:
    std::shared_ptr<WebGpuContext> context_;
    rhi::TextureDesc desc_;
    WGPUTexture texture_ = nullptr;
    WGPUTextureView view_ = nullptr;
    WGPUSampler sampler_ = nullptr;
};

// What the command list needs from any target this backend hands out: the views a render pass
// attaches and a sampled bind reads. Offscreen targets and the browser canvas image both derive
// from it, so the command list casts to this one type instead of to a concrete class. Casting every
// target to `WebGpuRenderTarget` made a canvas target (a sibling, not a subclass) read the wrong
// memory and begin a pass with no view.
class WebGpuTargetViews : public rhi::RenderTarget {
public:
    [[nodiscard]] virtual WGPUTextureView color_view() const = 0;
    // Null for 1-sample targets.
    [[nodiscard]] virtual WGPUTextureView resolve_view() const = 0;
    [[nodiscard]] virtual WGPUTextureView sampled_view() const = 0;
    // Null for a target that cannot be sampled (the canvas image).
    [[nodiscard]] virtual WGPUSampler sampler() const = 0;
};

class WebGpuRenderTarget final : public WebGpuTargetViews {
public:
    WebGpuRenderTarget(std::shared_ptr<WebGpuContext> context, const rhi::RenderTargetDesc& desc);
    ~WebGpuRenderTarget() override;

    [[nodiscard]] rhi::Extent2D extent() const override {
        return desc_.extent;
    }
    [[nodiscard]] rhi::TextureFormat format() const override {
        return desc_.format;
    }
    [[nodiscard]] std::uint32_t sample_count() const override {
        return desc_.sample_count;
    }
    [[nodiscard]] rhi::Filter filter() const override {
        return desc_.filter;
    }
    [[nodiscard]] rhi::AddressMode address() const override {
        return desc_.address;
    }

    [[nodiscard]] WGPUTexture resolved_texture() const {
        return resolve_ != nullptr ? resolve_ : color_;
    }
    [[nodiscard]] WGPUTextureView color_view() const override {
        return color_view_;
    }
    [[nodiscard]] WGPUTextureView resolve_view() const override {
        return resolve_view_;
    }
    // RHI 1.3 sampled view (CommandList::bind_sampled_target): the target is read through its
    // 1-sample image - the resolve view for a 4x target - with the sampler it was created with.
    [[nodiscard]] WGPUTextureView sampled_view() const override {
        return resolve_view_ != nullptr ? resolve_view_ : color_view_;
    }
    [[nodiscard]] WGPUSampler sampler() const override {
        return sampler_;
    }

private:
    std::shared_ptr<WebGpuContext> context_;
    rhi::RenderTargetDesc desc_;
    WGPUTexture color_ = nullptr;
    WGPUTextureView color_view_ = nullptr;
    WGPUTexture resolve_ = nullptr;
    WGPUTextureView resolve_view_ = nullptr;
    // Created with the target (like a texture's sampler) so a sampled bind never allocates.
    WGPUSampler sampler_ = nullptr;
};

class WebGpuPipeline final : public rhi::Pipeline {
public:
    WebGpuPipeline(std::shared_ptr<WebGpuContext> context, const rhi::PipelineDesc& desc);
    ~WebGpuPipeline() override;

    [[nodiscard]] std::uint32_t sample_count() const override {
        return sample_count_;
    }
    [[nodiscard]] WGPURenderPipeline handle() const {
        return pipeline_;
    }
    [[nodiscard]] WGPUBindGroupLayout bind_group_layout() const {
        return bind_group_layout_;
    }
    [[nodiscard]] std::uint32_t uniform_size() const {
        return uniform_size_;
    }
    // RHI 1.15: the layout declares the clip-record storage buffer at kBindingClipRecords.
    [[nodiscard]] bool declares_storage_buffer() const override {
        return storage_buffer_;
    }

private:
    std::shared_ptr<WebGpuContext> context_;
    bool storage_buffer_ = false;
    WGPUBindGroupLayout bind_group_layout_ = nullptr;
    WGPUPipelineLayout layout_ = nullptr;
    WGPURenderPipeline pipeline_ = nullptr;
    std::uint32_t sample_count_ = 1;
    std::uint32_t uniform_size_ = 0;
};

// RHI 1.22 compute. Storage buffers sit at bindings 0..count-1 of group 0; the push-constant block
// is a dynamic-offset uniform at this binding (WebGPU has no push constants).
inline constexpr std::uint32_t kBindingComputePush = rhi::kMaxComputeStorageBuffers;

class WebGpuComputePipeline final : public rhi::ComputePipeline {
public:
    WebGpuComputePipeline(std::shared_ptr<WebGpuContext> context,
                          const rhi::ComputePipelineDesc& desc);
    ~WebGpuComputePipeline() override;

    [[nodiscard]] std::uint32_t storage_buffer_count() const override {
        return storage_buffer_count_;
    }
    [[nodiscard]] std::uint32_t push_constant_size() const {
        return push_constant_size_;
    }
    [[nodiscard]] WGPUComputePipeline handle() const {
        return pipeline_;
    }
    [[nodiscard]] WGPUBindGroupLayout bind_group_layout() const {
        return bind_group_layout_;
    }

private:
    std::shared_ptr<WebGpuContext> context_;
    std::uint32_t storage_buffer_count_ = 0;
    std::uint32_t push_constant_size_ = 0;
    WGPUBindGroupLayout bind_group_layout_ = nullptr;
    WGPUPipelineLayout layout_ = nullptr;
    WGPUComputePipeline pipeline_ = nullptr;
};

// The compute half of a command list (RHI 1.16/1.18). It owns the compute pass: one opens on the
// first compute call and ends before any other encoder command, so the derived list calls
// `end_compute_pass()` ahead of a render pass, a copy and the submit. WebGPU orders the dispatches
// of one pass and makes each one's storage writes visible to the next, but `compute_barrier` still
// ends the pass, so the ordering the RHI documents never depends on that.
class WebGpuComputeCommands : public rhi::CommandList {
public:
    explicit WebGpuComputeCommands(std::shared_ptr<WebGpuContext> context);
    ~WebGpuComputeCommands() override;

    void bind_compute_pipeline(const rhi::ComputePipeline& pipeline) override;
    void bind_compute_buffer(std::uint32_t slot, const rhi::Buffer& buffer) override;
    void compute_push_constants(const void* data, std::size_t size) override;
    void dispatch(std::uint32_t x, std::uint32_t y, std::uint32_t z) override;
    void dispatch_indirect(const rhi::Buffer& buffer, std::size_t offset) override;
    void compute_barrier() override;
    void copy_buffer(const rhi::Buffer& source, rhi::Buffer& destination,
                     std::size_t size) override;
    void copy_buffer_to_texture(const rhi::Buffer& source, rhi::Texture& destination,
                                const rhi::BufferTextureCopy& copy) override;
    // RHI 1.31 (ADR-146): validated; WebGPU tracks usage itself, so this is a pass boundary.
    void transition_resources(std::span<const rhi::ResourceStateTransition> transitions) override;

protected:
    [[nodiscard]] virtual WGPUCommandEncoder compute_encoder() const = 0;
    [[nodiscard]] virtual bool render_pass_open() const = 0;
    void end_compute_pass();

private:
    void require_outside_render_pass(const char* call) const;
    void begin_dispatch();

    std::shared_ptr<WebGpuContext> compute_context_;
    const WebGpuComputePipeline* compute_pipeline_ = nullptr;
    std::array<const WebGpuBuffer*, rhi::kMaxComputeStorageBuffers> compute_buffers_{};
    WGPUComputePassEncoder compute_pass_ = nullptr;
    WGPUBindGroup compute_group_ = nullptr;
    WGPUBuffer compute_arena_ = nullptr;
    std::uint32_t compute_next_slice_ = 0;
    std::uint32_t compute_push_offset_ = 0;
    bool compute_push_written_ = false;
};

[[nodiscard]] std::unique_ptr<rhi::CommandList>
make_command_list(std::shared_ptr<WebGpuContext> context);

} // namespace tessera::rendering::webgpu
