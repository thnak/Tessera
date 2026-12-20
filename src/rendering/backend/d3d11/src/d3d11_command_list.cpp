// SPDX-License-Identifier: MIT

#include "d3d11_blit.hpp"
#include "d3d11_pipeline.hpp"
#include "d3d11_register_map.hpp"
#include "d3d11_resources.hpp"
#include "d3d11_targets.hpp"
#include "tessera/rendering/rhi/resource_state.hpp"
#include "tessera/rendering/rhi/timestamp.hpp"

#include <cstring>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace tessera::rendering::d3d11 {
namespace {

// The dynamic constant buffer behind push constants (a block is at most 128 bytes).
constexpr UINT kPushBufferBytes = 128;

bool region_fits(const rhi::Scissor& region, rhi::Extent2D extent) {
    if (region.x < 0 || region.y < 0 || region.width == 0 || region.height == 0) {
        return false;
    }
    return static_cast<std::uint64_t>(region.x) + region.width <= extent.width &&
           static_cast<std::uint64_t>(region.y) + region.height <= extent.height;
}

bool offset_region_fits(rhi::Offset2D offset, const rhi::Scissor& region, rhi::Extent2D extent) {
    if (offset.x < 0 || offset.y < 0) {
        return false;
    }
    return static_cast<std::uint64_t>(offset.x) + region.width <= extent.width &&
           static_cast<std::uint64_t>(offset.y) + region.height <= extent.height;
}

D3d11RenderTarget& as_target(const rhi::RenderTarget& target) {
    // Backend-tag contract like the other backends: the repo avoids RTTI, a foreign target is a
    // caller bug the RHI documents.
    return const_cast<D3d11RenderTarget&>(static_cast<const D3d11RenderTarget&>(target));
}

class D3d11CommandList final : public rhi::CommandList {
public:
    explicit D3d11CommandList(D3d11Device& device)
        : device_(device) {}

    void begin_render_pass(const rhi::RenderTarget& target,
                           const rhi::RenderTargetDesc& desc) override {
        if (in_pass_) {
            throw std::logic_error("begin_render_pass: the previous render pass is still active");
        }
        if (desc.sample_count != target.sample_count()) {
            throw std::invalid_argument(
                "begin_render_pass: descriptor sample count does not match the target");
        }
        D3d11RenderTarget& concrete = as_target(target);
        const auto guard = device_.lock();
        ID3D11RenderTargetView* views[] = {concrete.rtv()};
        device_.context()->OMSetRenderTargets(1, views, nullptr);
        const rhi::Extent2D extent = target.extent();
        const D3D11_VIEWPORT viewport{
            0, 0, static_cast<float>(extent.width), static_cast<float>(extent.height), 0, 1};
        device_.context()->RSSetViewports(1, &viewport);
        apply_scissor(rhi::Scissor{0, 0, extent.width, extent.height});
        if (bound_srv_ != nullptr && bound_srv_ == concrete.srv()) {
            // D3D11 unbinds a view that is also an output; do it explicitly so the debug layer is
            // quiet.
            ID3D11ShaderResourceView* none[] = {nullptr};
            device_.context()->PSSetShaderResources(kTextureRegister, 1, none);
            bound_srv_ = nullptr;
        }
        if (desc.load_op == rhi::LoadOp::Clear) {
            const float color[4] = {desc.clear_color.r, desc.clear_color.g, desc.clear_color.b,
                                    desc.clear_color.a};
            device_.context()->ClearRenderTargetView(concrete.rtv(), color);
        }
        pass_target_ = &concrete;
        in_pass_ = true;
    }

    void end_render_pass() override {
        if (pass_target_ != nullptr) {
            const auto guard = device_.lock();
            ID3D11RenderTargetView* none[] = {nullptr};
            device_.context()->OMSetRenderTargets(1, none, nullptr);
            pass_target_->resolve(device_.context());
            pass_target_->mark_content();
            pass_target_ = nullptr;
        }
        in_pass_ = false;
    }

    void bind_pipeline(const rhi::Pipeline& pipeline) override {
        const auto& concrete = static_cast<const D3d11Pipeline&>(pipeline);
        if (in_pass_ && concrete.sample_count() != pass_target_->sample_count()) {
            throw std::invalid_argument(
                "bind_pipeline: pipeline sample count does not match the render target");
        }
        const auto guard = device_.lock();
        ID3D11DeviceContext* context = device_.context();
        context->IASetInputLayout(concrete.input_layout());
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(concrete.vertex_shader(), nullptr, 0);
        context->PSSetShader(concrete.pixel_shader(), nullptr, 0);
        context->OMSetBlendState(concrete.blend_state(), nullptr, 0xFFFFFFFFU);
        context->OMSetDepthStencilState(concrete.depth_state(), 0);
        context->RSSetState(concrete.rasterizer_state());
        if (push_buffer_ == nullptr) {
            D3D11_BUFFER_DESC description{};
            description.ByteWidth = kPushBufferBytes;
            description.Usage = D3D11_USAGE_DYNAMIC;
            description.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            description.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            check_hr(device_.d3d()->CreateBuffer(&description, nullptr, &push_buffer_),
                     "CreateBuffer(push constants)");
        }
        ID3D11Buffer* constants[] = {push_buffer_.Get()};
        context->VSSetConstantBuffers(0, 1, constants);
        context->PSSetConstantBuffers(0, 1, constants);
        pipeline_ = &concrete;
    }

    void bind_vertex_buffer(const rhi::Buffer& buffer) override {
        const auto& concrete = static_cast<const D3d11Buffer&>(buffer);
        if (concrete.usage() != rhi::BufferUsage::Vertex) {
            throw std::invalid_argument("bind_vertex_buffer: the buffer is not a Vertex buffer");
        }
        vertex_buffer_ = &concrete;
    }

    void bind_texture(std::uint32_t slot, const rhi::Texture& texture) override {
        if (slot != 0) {
            throw std::invalid_argument("bind_texture: only slot 0 exists on this backend");
        }
        const auto& concrete = static_cast<const D3d11Texture&>(texture);
        bind_image(concrete.srv(), concrete.sampler());
    }

    void bind_storage_buffer(std::uint32_t slot, const rhi::Buffer& buffer) override {
        // The RHI numbers descriptor sets: 0 is the sampled image, 1 the storage set (ADR-068).
        if (slot != 1) {
            throw std::invalid_argument("bind_storage_buffer: the storage set is slot 1");
        }
        const auto& concrete = static_cast<const D3d11Buffer&>(buffer);
        if (concrete.usage() != rhi::BufferUsage::Storage || concrete.size() == 0) {
            throw std::invalid_argument("bind_storage_buffer: needs a non-empty Storage buffer");
        }
        if (pipeline_ == nullptr || !pipeline_->declares_storage_buffer()) {
            throw std::logic_error("bind_storage_buffer: the bound pipeline has no storage set");
        }
        const auto guard = device_.lock();
        ID3D11ShaderResourceView* views[] = {concrete.srv()};
        device_.context()->PSSetShaderResources(kStorageRegister, 1, views);
    }

    void bind_sampled_target(std::uint32_t slot, const rhi::RenderTarget& target) override {
        if (in_pass_) {
            throw std::logic_error("bind_sampled_target: render pass is still active");
        }
        if (slot != 0) {
            throw std::invalid_argument("bind_sampled_target: only slot 0 exists on this backend");
        }
        if (target.presentable()) {
            throw std::invalid_argument("bind_sampled_target: a swapchain image is not samplable");
        }
        const D3d11RenderTarget& concrete = as_target(target);
        if (!concrete.has_content()) {
            throw std::invalid_argument("bind_sampled_target: the target has no rendered content");
        }
        bind_image(concrete.srv(), concrete.sampler());
    }

    void set_viewport(const rhi::Viewport& viewport) override {
        const D3D11_VIEWPORT value{viewport.x,      viewport.y,         viewport.width,
                                   viewport.height, viewport.min_depth, viewport.max_depth};
        const auto guard = device_.lock();
        device_.context()->RSSetViewports(1, &value);
    }

    void set_scissor(const rhi::Scissor& scissor) override {
        const auto guard = device_.lock();
        apply_scissor(scissor);
    }

    void push_constants(const void* data, std::size_t size) override {
        if (pipeline_ == nullptr) {
            throw std::logic_error("push_constants: no pipeline is bound");
        }
        if (size > pipeline_->push_constant_size() || size > kPushBufferBytes) {
            throw std::invalid_argument("push_constants: more bytes than the pipeline declares");
        }
        if (size == 0) {
            return;
        }
        const auto guard = device_.lock();
        D3D11_MAPPED_SUBRESOURCE mapped{};
        check_hr(device_.context()->Map(push_buffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped),
                 "ID3D11DeviceContext::Map(push constants)");
        std::memset(mapped.pData, 0, kPushBufferBytes);
        std::memcpy(mapped.pData, data, size);
        device_.context()->Unmap(push_buffer_.Get(), 0);
    }

    void draw(std::uint32_t vertex_count, std::uint32_t first_vertex) override {
        if (!in_pass_) {
            throw std::logic_error("draw: no render pass is active");
        }
        if (pipeline_ == nullptr || (pipeline_->stride() != 0 && vertex_buffer_ == nullptr)) {
            throw std::logic_error("draw: a pipeline and its vertex buffer must be bound");
        }
        if (pipeline_->sample_count() != pass_target_->sample_count()) {
            throw std::invalid_argument(
                "draw: pipeline sample count does not match the render target");
        }
        const auto guard = device_.lock();
        if (pipeline_->stride() != 0) {
            ID3D11Buffer* buffers[] = {vertex_buffer_->gpu()};
            const UINT stride = pipeline_->stride();
            const UINT offset = 0;
            device_.context()->IASetVertexBuffers(0, 1, buffers, &stride, &offset);
        }
        device_.context()->Draw(vertex_count, first_vertex);
    }

    // A scaled copy is a fullscreen draw on D3D11 (d3d11_blit.cpp); it replaces all bound state, so
    // the caller binds its pipeline again, as after any pass.
    void blit_target(const rhi::RenderTarget& source, const rhi::RenderTarget& destination,
                     rhi::Filter filter) override {
        if (in_pass_) {
            throw std::logic_error("blit_target: render pass is still active");
        }
        blit_render_targets(device_, as_target(source), as_target(destination), filter);
        pipeline_ = nullptr;
        bound_srv_ = nullptr;
    }

    // Copies the target into `buffer` as tightly packed rows (the Vulkan/D3D12 readback contract).
    // The copy goes through a staging texture and the Map waits for the GPU, so this is a test and
    // tooling path, not a frame path.
    void copy_target_to_buffer(const rhi::RenderTarget& target, rhi::Buffer& buffer) override {
        if (in_pass_) {
            throw std::logic_error("copy_target_to_buffer: render pass is still active");
        }
        const rhi::Extent2D extent = target.extent();
        const std::size_t row_bytes =
            static_cast<std::size_t>(extent.width) * rhi::texture_format_bytes(target.format());
        if (buffer.size() < row_bytes * extent.height) {
            throw std::invalid_argument(
                "copy_target_to_buffer: the buffer is smaller than the target");
        }
        D3d11RenderTarget& concrete = as_target(target);
        D3D11_TEXTURE2D_DESC description{};
        concrete.resource()->GetDesc(&description);
        description.Usage = D3D11_USAGE_STAGING;
        description.BindFlags = 0;
        description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> staging;
        check_hr(device_.d3d()->CreateTexture2D(&description, nullptr, &staging),
                 "CreateTexture2D(readback)");
        std::vector<std::uint8_t> rows(row_bytes * extent.height);
        {
            const auto guard = device_.lock();
            device_.context()->CopyResource(staging.Get(), concrete.resource());
            D3D11_MAPPED_SUBRESOURCE mapped{};
            check_hr(device_.context()->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped),
                     "ID3D11DeviceContext::Map(readback)");
            for (std::uint32_t row = 0; row < extent.height; ++row) {
                std::memcpy(rows.data() + row * row_bytes,
                            static_cast<const std::uint8_t*>(mapped.pData) + row * mapped.RowPitch,
                            row_bytes);
            }
            device_.context()->Unmap(staging.Get(), 0);
        }
        buffer.write(rows.data(), rows.size());
    }

    void copy_target_region(const rhi::RenderTarget& source, const rhi::Scissor& source_region,
                            const rhi::RenderTarget& destination,
                            rhi::Offset2D destination_offset) override {
        if (in_pass_) {
            throw std::logic_error("copy_target_region: render pass is still active");
        }
        if (&source == &destination) {
            throw std::invalid_argument(
                "copy_target_region: source and destination must be different targets");
        }
        if (source.presentable()) {
            throw std::invalid_argument(
                "copy_target_region: a swapchain image is not a copy source");
        }
        if (source.sample_count() != 1 || destination.sample_count() != 1) {
            throw std::invalid_argument(
                "copy_target_region: multisampled targets are not supported");
        }
        if (source.format() != destination.format()) {
            throw std::invalid_argument(
                "copy_target_region: source and destination formats differ");
        }
        if (!region_fits(source_region, source.extent())) {
            throw std::invalid_argument("copy_target_region: source region exceeds the target");
        }
        if (!offset_region_fits(destination_offset, source_region, destination.extent())) {
            throw std::invalid_argument(
                "copy_target_region: destination offset plus region exceeds the target");
        }
        D3D11_BOX box{};
        box.left = static_cast<UINT>(source_region.x);
        box.top = static_cast<UINT>(source_region.y);
        box.right = box.left + source_region.width;
        box.bottom = box.top + source_region.height;
        box.front = 0;
        box.back = 1;
        D3d11RenderTarget& to = as_target(destination);
        const auto guard = device_.lock();
        device_.context()->CopySubresourceRegion(
            to.resource(), 0, static_cast<UINT>(destination_offset.x),
            static_cast<UINT>(destination_offset.y), 0, as_target(source).resource(), 0, &box);
        to.mark_content();
    }

    void copy_buffer_to_texture(const rhi::Buffer& source, rhi::Texture& destination,
                                const rhi::BufferTextureCopy& copy) override {
        if (in_pass_) {
            throw std::logic_error("copy_buffer_to_texture: render pass is still active");
        }
        const std::size_t pitch = rhi::checked_buffer_texture_copy(
            destination.extent(), destination.format(), copy, source.size());
        if (copy.region.empty()) {
            return;
        }
        const std::size_t row_bytes = static_cast<std::size_t>(copy.region.width) *
                                      rhi::texture_format_bytes(destination.format());
        std::vector<std::uint8_t> rows(row_bytes * copy.region.height);
        for (std::uint32_t row = 0; row < copy.region.height; ++row) {
            source.read(rows.data() + static_cast<std::size_t>(row) * row_bytes, row_bytes,
                        copy.buffer_offset + static_cast<std::size_t>(row) * pitch);
        }
        destination.write_region(copy.region, rows.data(), 0);
    }

    // D3D11 tracks resource states itself; the batch is validated like every backend and is then a
    // no-op.
    void transition_resources(std::span<const rhi::ResourceStateTransition> transitions) override {
        if (in_pass_) {
            throw std::logic_error("transition_resources: render pass is still active");
        }
        for (const rhi::ResourceStateTransition& transition : transitions) {
            rhi::validate_resource_state_transition(
                transition,
                transition.target != nullptr ? transition.target->presentable() : false);
        }
    }

    void submit() override {
        submit_async();
        (void)wait(~std::uint64_t{0});
    }

    // Arms a disjoint timestamp pair around this list's work (RHI 1.x timestamp seam). D3D11
    // queries are per object, so the slot ring the Vulkan backend needs does not exist here: the
    // list owns its queries and `slot` is only validated.
    bool begin_gpu_timestamps(std::uint32_t) override {
        if (!device_.timestamp_capability().usable()) {
            return false;
        }
        D3D11_QUERY_DESC disjoint_desc{};
        disjoint_desc.Query = D3D11_QUERY_TIMESTAMP_DISJOINT;
        D3D11_QUERY_DESC stamp_desc{};
        stamp_desc.Query = D3D11_QUERY_TIMESTAMP;
        if (FAILED(device_.d3d()->CreateQuery(&disjoint_desc, &disjoint_)) ||
            FAILED(device_.d3d()->CreateQuery(&stamp_desc, &stamp_begin_)) ||
            FAILED(device_.d3d()->CreateQuery(&stamp_desc, &stamp_end_))) {
            disjoint_.Reset();
            return false;
        }
        const auto guard = device_.lock();
        device_.context()->Begin(disjoint_.Get());
        device_.context()->End(stamp_begin_.Get());
        return true;
    }

    bool gpu_frame_time_ms(double& out_ms) const override {
        if (disjoint_ == nullptr || !is_complete()) {
            return false;
        }
        const auto guard = device_.lock();
        ID3D11DeviceContext* context = device_.context();
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint{};
        UINT64 begin = 0;
        UINT64 end = 0;
        constexpr UINT kNoFlush = D3D11_ASYNC_GETDATA_DONOTFLUSH;
        if (context->GetData(disjoint_.Get(), &disjoint, sizeof(disjoint), kNoFlush) != S_OK ||
            context->GetData(stamp_begin_.Get(), &begin, sizeof(begin), kNoFlush) != S_OK ||
            context->GetData(stamp_end_.Get(), &end, sizeof(end), kNoFlush) != S_OK ||
            disjoint.Disjoint || disjoint.Frequency == 0) {
            return false;
        }
        const std::optional<double> interval =
            rhi::timestamp_interval_ms(begin, end, 1.0e9 / static_cast<double>(disjoint.Frequency));
        if (!interval) {
            return false;
        }
        out_ms = *interval;
        return true;
    }

    void submit_async() override {
        if (in_pass_) {
            throw std::logic_error("submit: render pass still open");
        }
        const auto guard = device_.lock();
        if (disjoint_ != nullptr) {
            device_.context()->End(stamp_end_.Get());
            device_.context()->End(disjoint_.Get());
        }
        D3D11_QUERY_DESC query_desc{};
        query_desc.Query = D3D11_QUERY_EVENT;
        query_.Reset();
        check_hr(device_.d3d()->CreateQuery(&query_desc, &query_), "CreateQuery(event)");
        device_.context()->End(query_.Get());
        device_.context()->Flush();
        submitted_ = true;
    }

    [[nodiscard]] bool is_complete() const override {
        if (!submitted_) {
            return false;
        }
        if (complete_) {
            return true;
        }
        const auto guard = device_.lock();
        BOOL done = FALSE;
        const HRESULT result = device_.context()->GetData(query_.Get(), &done, sizeof(done),
                                                          D3D11_ASYNC_GETDATA_DONOTFLUSH);
        complete_ = result == S_OK && done != FALSE;
        return complete_;
    }

    [[nodiscard]] bool wait(std::uint64_t timeout_ms) override {
        const ULONGLONG start = GetTickCount64();
        while (!is_complete()) {
            if (timeout_ms != ~std::uint64_t{0} && GetTickCount64() - start >= timeout_ms) {
                return false;
            }
            Sleep(0);
        }
        return true;
    }

private:
    // Locked by the caller.
    void apply_scissor(const rhi::Scissor& scissor) {
        const LONG left = scissor.x < 0 ? 0 : scissor.x;
        const LONG top = scissor.y < 0 ? 0 : scissor.y;
        const LONG right = scissor.x + static_cast<LONG>(scissor.width);
        const LONG bottom = scissor.y + static_cast<LONG>(scissor.height);
        const D3D11_RECT rect{left, top, right < left ? left : right, bottom < top ? top : bottom};
        device_.context()->RSSetScissorRects(1, &rect);
    }

    void bind_image(ID3D11ShaderResourceView* view, ID3D11SamplerState* sampler) {
        const auto guard = device_.lock();
        ID3D11ShaderResourceView* views[] = {view};
        ID3D11SamplerState* samplers[] = {sampler};
        device_.context()->PSSetShaderResources(kTextureRegister, 1, views);
        device_.context()->PSSetSamplers(kSamplerRegister, 1, samplers);
        bound_srv_ = view;
    }

    D3d11Device& device_;
    D3d11RenderTarget* pass_target_ = nullptr;
    const D3d11Pipeline* pipeline_ = nullptr;
    const D3d11Buffer* vertex_buffer_ = nullptr;
    ID3D11ShaderResourceView* bound_srv_ = nullptr;
    ComPtr<ID3D11Buffer> push_buffer_;
    ComPtr<ID3D11Query> query_;
    ComPtr<ID3D11Query> disjoint_;
    ComPtr<ID3D11Query> stamp_begin_;
    ComPtr<ID3D11Query> stamp_end_;
    bool in_pass_ = false;
    bool submitted_ = false;
    mutable bool complete_ = false;
};

} // namespace

std::unique_ptr<rhi::CommandList> make_command_list(D3d11Device& device) {
    return std::make_unique<D3d11CommandList>(device);
}

} // namespace tessera::rendering::d3d11
