// SPDX-License-Identifier: MIT

#pragma once

#include "d3d12_resources.hpp"

namespace tessera::rendering::d3d12 {

class D3d12CommandList final : public rhi::CommandList {
public:
    explicit D3d12CommandList(D3d12Device& device);
    ~D3d12CommandList() override;

    void begin_render_pass(const rhi::RenderTarget& target,
                           const rhi::RenderTargetDesc& desc) override;
    void end_render_pass() override;
    void bind_pipeline(const rhi::Pipeline& pipeline) override;
    void bind_vertex_buffer(const rhi::Buffer& buffer) override;
    void bind_texture(std::uint32_t slot, const rhi::Texture& texture) override;
    void bind_storage_buffer(std::uint32_t slot, const rhi::Buffer& buffer) override;
    void bind_sampled_target(std::uint32_t slot, const rhi::RenderTarget& target) override;
    // RHI 1.35/1.37 external textures (d3d12_external_texture.cpp).
    void use_external_texture(const rhi::ExternalTexture& texture) override;
    void bind_external_texture(std::uint32_t slot, const rhi::ExternalTexture& texture) override;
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
    // RHI 1.31 abstract resource-state transitions (d3d12_resource_state.cpp, ADR-146).
    void transition_resources(std::span<const rhi::ResourceStateTransition> transitions) override;
    void submit() override;
    void submit_async() override;
    [[nodiscard]] bool is_complete() const override;
    [[nodiscard]] bool wait(std::uint64_t timeout_ms) override;

private:
    void require_recording(const char* what) const;
    void set_sampled(D3D12_CPU_DESCRIPTOR_HANDLE srv, rhi::Filter filter, rhi::AddressMode address);
    void flush_bindings();

    D3d12Device& device_;
    ComPtr<ID3D12CommandAllocator> allocator_;
    ComPtr<ID3D12GraphicsCommandList> list_;
    std::vector<ComPtr<IUnknown>> transient_;
    std::uint64_t fence_value_ = 0;
    bool submitted_ = false;
    bool pass_active_ = false;

    const D3d12RenderTarget* target_ = nullptr;
    const D3d12RenderTarget* sampled_target_ = nullptr;
    const D3d12Pipeline* pipeline_ = nullptr;
    ID3D12RootSignature* root_ = nullptr;
    const D3d12Buffer* vertex_buffer_ = nullptr;
    // External textures this list uses, in first-use order (RHI 1.37).
    std::array<const D3d12ExternalTexture*, rhi::kMaxExternalTexturesPerList> externals_{};
    std::uint32_t external_count_ = 0;

    // Root arguments are replayed from these before a draw, because a root signature change
    // discards them and a pipeline may be bound before the texture it samples.
    std::array<std::uint8_t, kMaxPushConstantBytes> constants_{};
    D3D12_GPU_DESCRIPTOR_HANDLE srv_gpu_{};
    D3D12_GPU_DESCRIPTOR_HANDLE sampler_gpu_{};
    // The chroma plane's ring slot; read only by a pipeline with a chroma table (RHI 1.37).
    D3D12_GPU_DESCRIPTOR_HANDLE chroma_gpu_{};
    bool texture_bound_ = false;
    bool chroma_bound_ = false;
    D3D12_CPU_DESCRIPTOR_HANDLE last_srv_{};
    D3D12_GPU_VIRTUAL_ADDRESS storage_address_ = 0;
    bool constants_dirty_ = true;
    bool texture_dirty_ = true;
    bool storage_dirty_ = true;
    bool vertex_dirty_ = true;
};

} // namespace tessera::rendering::d3d12
