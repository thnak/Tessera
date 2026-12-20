// SPDX-License-Identifier: MIT

#include "d3d11_resources.hpp"
#include "d3d11_targets.hpp"
#include "tessera/rendering/rhi/resource_state.hpp"

#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace tessera::rendering::d3d11 {
namespace {

constexpr const char* kPipelineSlice =
    " needs the pipeline slice of the D3D11 backend (ADR-150 slice 3)";

[[noreturn]] void not_yet(const char* what) {
    throw std::runtime_error(std::string(what) + kPipelineSlice);
}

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
            pass_target_->mark_content();
            pass_target_ = nullptr;
        }
        in_pass_ = false;
    }

    void bind_pipeline(const rhi::Pipeline&) override {
        not_yet("bind_pipeline");
    }
    void bind_vertex_buffer(const rhi::Buffer&) override {
        not_yet("bind_vertex_buffer");
    }
    void bind_texture(std::uint32_t, const rhi::Texture&) override {
        not_yet("bind_texture");
    }
    void bind_sampled_target(std::uint32_t, const rhi::RenderTarget&) override {
        not_yet("bind_sampled_target");
    }
    void set_viewport(const rhi::Viewport&) override {
        not_yet("set_viewport");
    }
    void set_scissor(const rhi::Scissor&) override {
        not_yet("set_scissor");
    }
    void push_constants(const void*, std::size_t) override {
        not_yet("push_constants");
    }
    void draw(std::uint32_t, std::uint32_t) override {
        not_yet("draw");
    }
    void blit_target(const rhi::RenderTarget&, const rhi::RenderTarget&, rhi::Filter) override {
        not_yet("blit_target");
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

    void submit_async() override {
        if (in_pass_) {
            throw std::logic_error("submit: render pass still open");
        }
        const auto guard = device_.lock();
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
    D3d11Device& device_;
    D3d11RenderTarget* pass_target_ = nullptr;
    ComPtr<ID3D11Query> query_;
    bool in_pass_ = false;
    bool submitted_ = false;
    mutable bool complete_ = false;
};

} // namespace

std::unique_ptr<rhi::CommandList> make_command_list(D3d11Device& device) {
    return std::make_unique<D3d11CommandList>(device);
}

} // namespace tessera::rendering::d3d11
