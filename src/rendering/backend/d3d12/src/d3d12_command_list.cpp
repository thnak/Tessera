// SPDX-License-Identifier: MIT

#include "d3d12_command_list.hpp"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>

namespace tessera::rendering::d3d12 {
namespace {

const D3d12RenderTarget& target_cast(const rhi::RenderTarget& target) {
    return static_cast<const D3d12RenderTarget&>(target);
}

} // namespace

D3d12CommandList::D3d12CommandList(D3d12Device& device)
    : device_(device) {
    device.reap();
    const HRESULT made = device.d3d()->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                              IID_PPV_ARGS(&allocator_));
    if (FAILED(made)) {
        device.check_lost();
    }
    check_hr(made, "CreateCommandAllocator");
    check_hr(device.d3d()->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator_.Get(),
                                             nullptr, IID_PPV_ARGS(&list_)),
             "CreateCommandList");
    ID3D12DescriptorHeap* heaps[] = {device.srv_heap(), device.sampler_heap()};
    list_->SetDescriptorHeaps(2, heaps);
}

D3d12CommandList::~D3d12CommandList() {
    if (submitted_) {
        // The GPU may still be executing it: the device keeps both until the fence is reached.
        device_.retire(std::move(list_));
        device_.retire(std::move(allocator_));
    }
}

void D3d12CommandList::require_recording(const char* what) const {
    if (submitted_) {
        throw std::logic_error(std::string(what) + ": the command list was already submitted");
    }
}

void D3d12CommandList::begin_render_pass(const rhi::RenderTarget& target,
                                         const rhi::RenderTargetDesc& desc) {
    require_recording("begin_render_pass");
    if (pass_active_) {
        throw std::runtime_error("begin_render_pass: the previous render pass is still active");
    }
    const D3d12RenderTarget& render_target = target_cast(target);
    if (sampled_target_ == &render_target) {
        throw std::invalid_argument(
            "begin_render_pass: the target is bound as a sampled texture; a target cannot be "
            "sampled while it is the pass's color attachment");
    }
    if (desc.sample_count != render_target.sample_count()) {
        throw std::invalid_argument(
            "begin_render_pass: descriptor sample count " + std::to_string(desc.sample_count) +
            " does not match target sample count " + std::to_string(render_target.sample_count()));
    }
    if (render_target.msaa() != nullptr) {
        transition(list_.Get(), render_target.msaa(), render_target.msaa_state,
                   D3D12_RESOURCE_STATE_RENDER_TARGET);
    } else {
        transition(list_.Get(), render_target.image(), render_target.image_state,
                   D3D12_RESOURCE_STATE_RENDER_TARGET);
    }
    const D3D12_CPU_DESCRIPTOR_HANDLE rtv = render_target.rtv();
    list_->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    if (desc.load_op == rhi::LoadOp::Clear) {
        const float color[4] = {desc.clear_color.r, desc.clear_color.g, desc.clear_color.b,
                                desc.clear_color.a};
        list_->ClearRenderTargetView(rtv, color, 0, nullptr);
    }
    const rhi::Extent2D extent = render_target.extent();
    const D3D12_VIEWPORT viewport{
        0.0f, 0.0f, static_cast<float>(extent.width), static_cast<float>(extent.height),
        0.0f, 1.0f};
    const D3D12_RECT scissor{0, 0, static_cast<LONG>(extent.width),
                             static_cast<LONG>(extent.height)};
    list_->RSSetViewports(1, &viewport);
    list_->RSSetScissorRects(1, &scissor);
    target_ = &render_target;
    pass_active_ = true;
    // The pass that follows binds its own state, but a pipeline bound before the pass stays bound.
    vertex_dirty_ = true;
}

void D3d12CommandList::end_render_pass() {
    if (!pass_active_) {
        throw std::logic_error("end_render_pass: no render pass is active");
    }
    const D3d12RenderTarget& render_target = *target_;
    if (render_target.msaa() != nullptr) {
        transition(list_.Get(), render_target.msaa(), render_target.msaa_state,
                   D3D12_RESOURCE_STATE_RESOLVE_SOURCE);
        transition(list_.Get(), render_target.image(), render_target.image_state,
                   D3D12_RESOURCE_STATE_RESOLVE_DEST);
        list_->ResolveSubresource(render_target.image(), 0, render_target.msaa(), 0,
                                  dxgi_format(render_target.format()));
        transition(list_.Get(), render_target.msaa(), render_target.msaa_state,
                   D3D12_RESOURCE_STATE_RENDER_TARGET);
        transition(list_.Get(), render_target.image(), render_target.image_state, kReadable);
    } else {
        transition(list_.Get(), render_target.image(), render_target.image_state,
                   render_target.presentable() ? D3D12_RESOURCE_STATE_PRESENT : kReadable);
    }
    render_target.has_content = true;
    pass_active_ = false;
    target_ = nullptr;
    // The pass that drew with a sampled bind is over, so the target may be rendered into again.
    sampled_target_ = nullptr;
}

void D3d12CommandList::bind_pipeline(const rhi::Pipeline& pipeline) {
    require_recording("bind_pipeline");
    const auto& d3d_pipeline = static_cast<const D3d12Pipeline&>(pipeline);
    if (target_ != nullptr && pass_active_ &&
        d3d_pipeline.sample_count() != target_->sample_count()) {
        throw std::runtime_error(
            "bind_pipeline: pipeline sample count " + std::to_string(d3d_pipeline.sample_count()) +
            " does not match target sample count " + std::to_string(target_->sample_count()));
    }
    pipeline_ = &d3d_pipeline;
    list_->SetPipelineState(d3d_pipeline.state());
    if (root_ != d3d_pipeline.root()) {
        root_ = d3d_pipeline.root();
        list_->SetGraphicsRootSignature(root_);
        constants_dirty_ = true;
        texture_dirty_ = true;
        storage_dirty_ = true;
    }
    vertex_dirty_ = true;
}

void D3d12CommandList::bind_vertex_buffer(const rhi::Buffer& buffer) {
    require_recording("bind_vertex_buffer");
    vertex_buffer_ = &static_cast<const D3d12Buffer&>(buffer);
    vertex_dirty_ = true;
}

void D3d12CommandList::set_sampled(D3D12_CPU_DESCRIPTOR_HANDLE srv, rhi::Filter filter,
                                   rhi::AddressMode address) {
    // The same view again needs no new ring slot, only the sampler it is read with.
    if (!texture_bound_ || srv.ptr != last_srv_.ptr) {
        srv_gpu_ = device_.allocate_srv(srv);
        last_srv_ = srv;
        texture_bound_ = true;
    }
    sampler_gpu_ = device_.sampler(filter, address);
    texture_dirty_ = true;
}

void D3d12CommandList::bind_texture(std::uint32_t slot, const rhi::Texture& texture) {
    require_recording("bind_texture");
    if (pipeline_ == nullptr) {
        throw std::runtime_error("bind_texture: missing pipeline");
    }
    if (slot != 0) {
        throw std::invalid_argument(
            "bind_texture: the layout declares a sampled image at slot 0 only");
    }
    const auto& d3d_texture = static_cast<const D3d12Texture&>(texture);
    if (d3d_texture.sample_count() != 1) {
        throw std::invalid_argument("bind_texture: a multisampled texture cannot be sampled");
    }
    set_sampled(d3d_texture.srv(), d3d_texture.filter(), d3d_texture.address());
    // A texture occupies the slot the sampled target had, so a pass on that target is legal again.
    sampled_target_ = nullptr;
}

void D3d12CommandList::bind_sampled_target(std::uint32_t slot, const rhi::RenderTarget& target) {
    require_recording("bind_sampled_target");
    if (pass_active_) {
        throw std::logic_error("bind_sampled_target: record it outside a render pass");
    }
    const D3d12RenderTarget& render_target = target_cast(target);
    if (render_target.presentable()) {
        throw std::invalid_argument("bind_sampled_target: a swapchain image cannot be sampled");
    }
    if (!render_target.has_content) {
        throw std::invalid_argument("bind_sampled_target: the target has no rendered content");
    }
    if (pipeline_ == nullptr) {
        throw std::runtime_error("bind_sampled_target: missing pipeline");
    }
    if (slot != 0) {
        throw std::invalid_argument(
            "bind_sampled_target: the layout declares a sampled image at slot 0 only");
    }
    transition(list_.Get(), render_target.image(), render_target.image_state, kReadable);
    set_sampled(render_target.srv(), render_target.filter(), render_target.address());
    sampled_target_ = &render_target;
}

void D3d12CommandList::bind_storage_buffer(std::uint32_t slot, const rhi::Buffer& buffer) {
    require_recording("bind_storage_buffer");
    const auto& d3d_buffer = static_cast<const D3d12Buffer&>(buffer);
    if (d3d_buffer.size() == 0) {
        throw std::invalid_argument("bind_storage_buffer: the buffer is empty");
    }
    if (d3d_buffer.usage() != rhi::BufferUsage::Storage) {
        throw std::invalid_argument("bind_storage_buffer: the buffer was not created as Storage");
    }
    if (pipeline_ == nullptr) {
        throw std::runtime_error("bind_storage_buffer: missing pipeline");
    }
    if (!pipeline_->declares_storage_buffer()) {
        throw std::logic_error(
            "bind_storage_buffer: the pipeline's layout declares no storage buffer");
    }
    if (slot != 1) {
        throw std::invalid_argument(
            "bind_storage_buffer: the storage buffer is descriptor set 1 on this backend");
    }
    storage_address_ = d3d_buffer.resource()->GetGPUVirtualAddress();
    storage_dirty_ = true;
}

void D3d12CommandList::set_viewport(const rhi::Viewport& viewport) {
    require_recording("set_viewport");
    const D3D12_VIEWPORT value{viewport.x,      viewport.y,         viewport.width,
                               viewport.height, viewport.min_depth, viewport.max_depth};
    list_->RSSetViewports(1, &value);
}

void D3d12CommandList::set_scissor(const rhi::Scissor& scissor) {
    require_recording("set_scissor");
    const LONG left = std::max<LONG>(scissor.x, 0);
    const LONG top = std::max<LONG>(scissor.y, 0);
    const D3D12_RECT value{left, top,
                           std::max<LONG>(left, scissor.x + static_cast<LONG>(scissor.width)),
                           std::max<LONG>(top, scissor.y + static_cast<LONG>(scissor.height))};
    list_->RSSetScissorRects(1, &value);
}

void D3d12CommandList::push_constants(const void* data, std::size_t size) {
    require_recording("push_constants");
    if (pipeline_ == nullptr) {
        throw std::runtime_error("push_constants: missing pipeline");
    }
    if (size % 4U != 0U || size > pipeline_->push_constant_size()) {
        throw std::invalid_argument("push_constants: size exceeds the pipeline's constant range");
    }
    if (size != 0) {
        std::memcpy(constants_.data(), data, size);
        constants_dirty_ = true;
    }
}

void D3d12CommandList::flush_bindings() {
    if (constants_dirty_ && pipeline_->constants_index != D3d12Pipeline::kNoRoot) {
        list_->SetGraphicsRoot32BitConstants(
            pipeline_->constants_index, pipeline_->push_constant_size() / 4U, constants_.data(), 0);
    }
    constants_dirty_ = false;
    if (texture_dirty_ && pipeline_->texture_index != D3d12Pipeline::kNoRoot) {
        if (!texture_bound_) {
            throw std::runtime_error("draw: the pipeline samples a texture and none is bound");
        }
        list_->SetGraphicsRootDescriptorTable(pipeline_->texture_index, srv_gpu_);
        list_->SetGraphicsRootDescriptorTable(pipeline_->sampler_index, sampler_gpu_);
        if (pipeline_->chroma_index != D3d12Pipeline::kNoRoot) {
            if (!chroma_bound_) {
                throw std::runtime_error("draw: the pipeline samples NV12 and no NV12 external "
                                         "texture is bound");
            }
            list_->SetGraphicsRootDescriptorTable(pipeline_->chroma_index, chroma_gpu_);
        }
    }
    texture_dirty_ = false;
    if (storage_dirty_ && pipeline_->storage_index != D3d12Pipeline::kNoRoot) {
        // Address 0 is a null root descriptor: the shader reads zeros, which is what a program
        // that declared no record list expects.
        list_->SetGraphicsRootShaderResourceView(pipeline_->storage_index, storage_address_);
    }
    storage_dirty_ = false;
    if (vertex_dirty_) {
        if (vertex_buffer_ != nullptr && pipeline_->stride() > 0) {
            const D3D12_VERTEX_BUFFER_VIEW view{vertex_buffer_->resource()->GetGPUVirtualAddress(),
                                                static_cast<UINT>(vertex_buffer_->size()),
                                                pipeline_->stride()};
            list_->IASetVertexBuffers(0, 1, &view);
        }
        vertex_dirty_ = false;
    }
}

void D3d12CommandList::draw(std::uint32_t vertex_count, std::uint32_t first_vertex) {
    require_recording("draw");
    if (!pass_active_) {
        throw std::runtime_error("draw: no render pass is active");
    }
    if (pipeline_ == nullptr) {
        throw std::runtime_error("draw: missing pipeline");
    }
    flush_bindings();
    list_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list_->DrawInstanced(vertex_count, 1, first_vertex, 0);
}

void D3d12CommandList::submit_async() {
    require_recording("submit");
    if (pass_active_) {
        throw std::runtime_error("submit: render pass is still active");
    }
    check_hr(list_->Close(), "ID3D12GraphicsCommandList::Close");
    // The producers' fence edges bracket this submission on the queue: the waits go in front of it
    // and the signals behind it, so a released texture is never handed back before it was sampled.
    std::array<rhi::ExternalFenceEdges::Pending, rhi::kMaxExternalTexturesPerList> edges{};
    for (std::uint32_t index = 0; index < external_count_; ++index) {
        edges[index] = externals_[index]->take_edges();
        if (edges[index].wait) {
            check_hr(device_.queue()->Wait(externals_[index]->fence(), *edges[index].wait),
                     "ID3D12CommandQueue::Wait(external)");
        }
    }
    fence_value_ = device_.execute(list_.Get());
    submitted_ = true;
    for (std::uint32_t index = 0; index < external_count_; ++index) {
        if (edges[index].signal) {
            check_hr(device_.queue()->Signal(externals_[index]->fence(), *edges[index].signal),
                     "ID3D12CommandQueue::Signal(external)");
        }
    }
    // Temporary buffers of readback copies live until this submission has finished.
    for (ComPtr<IUnknown>& object : transient_) {
        device_.retire(std::move(object));
    }
    transient_.clear();
}

void D3d12CommandList::submit() {
    submit_async();
    device_.wait_for(fence_value_, INFINITE);
    device_.check_lost();
}

bool D3d12CommandList::is_complete() const {
    return submitted_ && device_.is_reached(fence_value_);
}

bool D3d12CommandList::wait(std::uint64_t timeout_ms) {
    if (!submitted_) {
        return false;
    }
    return device_.wait_for(fence_value_, timeout_ms);
}

} // namespace tessera::rendering::d3d12
