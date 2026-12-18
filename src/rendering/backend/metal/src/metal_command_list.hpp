// SPDX-License-Identifier: MIT

#pragma once

// The Metal command list class, private to src/rendering/backend/metal/src/. It lives in a header
// so the render and blit half (metal_command_list.mm) and the compute half (metal_compute.mm) stay
// separate translation units under the file-size limit.

#include "metal_internal.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace tessera::rendering::metal {

class MetalCommandList final : public rhi::CommandList {
public:
    explicit MetalCommandList(MetalDevice& device)
        : device_(device) {}
    // A list dropped mid-pass (a validation error threw between begin and end) must still close its
    // encoder: Metal aborts the process on an encoder released without endEncoding.
    ~MetalCommandList() override {
        end_encoder();
    }

    void begin_render_pass(const rhi::RenderTarget& target,
                           const rhi::RenderTargetDesc& desc) override;
    void end_render_pass() override;
    void bind_pipeline(const rhi::Pipeline& pipeline) override;
    void bind_vertex_buffer(const rhi::Buffer& buffer) override;
    void bind_storage_buffer(std::uint32_t slot, const rhi::Buffer& buffer) override;
    void bind_texture(std::uint32_t slot, const rhi::Texture& texture) override;
    void bind_sampled_target(std::uint32_t slot, const rhi::RenderTarget& target) override;
    void bind_texture_array(std::uint32_t slot,
                            const std::vector<const rhi::Texture*>& textures) override;
    void set_viewport(const rhi::Viewport& viewport) override;
    void set_scissor(const rhi::Scissor& scissor) override;
    void push_constants(const void* data, std::size_t size) override;
    void draw(std::uint32_t vertex_count, std::uint32_t first_vertex) override;
    void copy_target_to_buffer(const rhi::RenderTarget& target, rhi::Buffer& buffer) override;
    void copy_target_region(const rhi::RenderTarget& source, const rhi::Scissor& source_region,
                            const rhi::RenderTarget& destination,
                            rhi::Offset2D destination_offset) override;
    void blit_target(const rhi::RenderTarget& source, const rhi::RenderTarget& destination,
                     rhi::Filter filter) override;
    // Compute (RHI 1.16/1.18, issue #946): metal_compute.mm.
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
    // RHI 1.31 (ADR-146): validated; Metal has no layouts and hazard-tracked access.
    void transition_resources(std::span<const rhi::ResourceStateTransition> transitions) override;

    void submit() override;
    void submit_async() override;
    [[nodiscard]] bool is_complete() const override;
    [[nodiscard]] bool wait(std::uint64_t timeout_ms) override;

private:
    void require_pass(const char* what) const;
    void require_outside_pass(const char* what) const;
    void require_pipeline(const char* what) const;
    // Records the push-constant block and the storage buffer on the open encoder at the slots the
    // bound pipeline's program uses. Re-run whenever the pipeline, the block or the buffer changes,
    // because the fragment slots differ between programs (metal_shader_registry.hpp).
    void apply_push_constants();
    void apply_storage_buffer();
    // Ends the open render encoder, if any. A blit or a sampled bind needs this.
    void end_encoder();
    // Starts the command buffer on first use. A list may record several sequential passes; only the
    // first one starts the buffer (docs/guides/writing-a-backend.md section 3).
    void ensure_command_buffer();
    void encode_signal_and_commit();
    // Starts the compute encoder on first use and replays the pipeline, buffers and push block the
    // list recorded, because a compute encoder has no state of its own and a render pass or a blit
    // in between ended the previous one.
    void ensure_compute_encoder();
    void require_compute_recordable(const char* what) const;
    // Remembers a swapchain image this list wrote, so the buffer presents it before commit.
    void note_presentable(const MetalRenderTarget& target);

    MetalDevice& device_;
    id<MTLCommandBuffer> command_buffer_ = nil;
    id<MTLRenderCommandEncoder> encoder_ = nil;
    id<MTLComputeCommandEncoder> compute_encoder_ = nil;
    // Compute state, kept on the list so it survives the encoder: the bound pipeline, the storage
    // buffers by slot and the last push block.
    const MetalComputePipeline* compute_pipeline_ = nullptr;
    std::array<id<MTLBuffer>, rhi::kMaxComputeStorageBuffers> compute_buffers_{};
    std::vector<std::uint8_t> compute_push_;
    const MetalPipeline* pipeline_ = nullptr;
    const MetalBuffer* vertex_buffer_ = nullptr;
    // RHI 1.12: the read-only storage buffer, applied at the bound pipeline's fragment slot.
    const MetalBuffer* storage_buffer_ = nullptr;
    std::uint32_t pass_sample_count_ = 1;
    bool in_pass_ = false;
    bool submitted_ = false;
    // The swapchain image a pass or blit of this list wrote; presented by the buffer at commit.
    const MetalRenderTarget* present_target_ = nullptr;
    std::uint64_t completion_value_ = 0;
    // The push-constant block, uploaded as a uniform buffer at binding 0 (MSL has no push
    // constants; the portable shader branch reads a std140 uniform instead).
    std::vector<std::uint8_t> push_constants_;
    // Texture binds recorded before an encoder existed. Metal can only set a texture on an
    // encoder, and the RHI allows binding before begin_render_pass, so they are held here and
    // applied when the encoder opens.
    struct PendingTexture {
        std::uint32_t slot = 0;
        id<MTLTexture> texture = nil;
        // The state the texture is read with, at the same index (a sampler is a separate argument
        // in the cross-compiled MSL, `sampler(n)` beside `texture(n)`).
        id<MTLSamplerState> sampler = nil;
    };
    // Records a texture and sampler at `slot`, replacing an earlier bind of the same slot, and sets
    // them on the open encoder. Replacing keeps the list bounded when a batch re-binds an array.
    void remember_texture(std::uint32_t slot, id<MTLTexture> texture, id<MTLSamplerState> sampler);
    std::vector<PendingTexture> pending_textures_;
};

} // namespace tessera::rendering::metal
