// SPDX-License-Identifier: MIT
//
// The copy commands of D3d12CommandList: readback, region copy and the (absent) filtered blit.

#include "d3d12_command_list.hpp"

#include <stdexcept>
#include <string>

namespace tessera::rendering::d3d12 {
namespace {

const D3d12RenderTarget& target_cast(const rhi::RenderTarget& target) {
    return static_cast<const D3d12RenderTarget&>(target);
}

D3D12_RESOURCE_DESC buffer_desc(UINT64 size) {
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = size;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_UNKNOWN;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    return desc;
}

bool inside(const rhi::Scissor& region, rhi::Extent2D extent) {
    return region.x >= 0 && region.y >= 0 &&
           static_cast<std::uint64_t>(region.x) + region.width <= extent.width &&
           static_cast<std::uint64_t>(region.y) + region.height <= extent.height;
}

} // namespace

void D3d12CommandList::copy_target_to_buffer(const rhi::RenderTarget& target, rhi::Buffer& buffer) {
    require_recording("copy_target_to_buffer");
    if (pass_active_) {
        throw std::runtime_error("copy_target_to_buffer: render pass is still active");
    }
    const D3d12RenderTarget& source = target_cast(target);
    if (source.presentable()) {
        throw std::runtime_error("copy_target_to_buffer: swapchain images are not readable");
    }
    auto& destination = static_cast<D3d12Buffer&>(buffer);
    if (destination.usage() != rhi::BufferUsage::Readback) {
        throw std::invalid_argument("copy_target_to_buffer: the buffer is not a Readback buffer");
    }
    const rhi::Extent2D extent = source.extent();
    const std::size_t row_bytes =
        static_cast<std::size_t>(extent.width) * rhi::texture_format_bytes(source.format());
    if (destination.size() < row_bytes * extent.height) {
        throw std::invalid_argument("copy_target_to_buffer: the buffer is smaller than the target");
    }

    transition(list_.Get(), source.image(), source.image_state, kReadable);
    D3D12_TEXTURE_COPY_LOCATION origin{};
    origin.pResource = source.image();
    origin.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    D3D12_TEXTURE_COPY_LOCATION sink{};
    sink.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    sink.PlacedFootprint.Footprint.Format = dxgi_format(source.format());
    sink.PlacedFootprint.Footprint.Width = extent.width;
    sink.PlacedFootprint.Footprint.Height = extent.height;
    sink.PlacedFootprint.Footprint.Depth = 1;

    if (row_bytes % rhi::kTextureCopyRowAlignment == 0) {
        // Rows are already 256-byte aligned: the texture copies straight into the caller's buffer.
        sink.pResource = destination.resource();
        sink.PlacedFootprint.Footprint.RowPitch = static_cast<UINT>(row_bytes);
        list_->CopyTextureRegion(&sink, 0, 0, 0, &origin, nullptr);
        return;
    }

    // D3D12 wants a 256-byte row pitch and the RHI promises tightly packed bytes, so the texture
    // lands in an aligned scratch buffer and each row is copied on to its packed position.
    const std::size_t pitch = rhi::aligned_texture_copy_pitch(extent.width, source.format());
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    const D3D12_RESOURCE_DESC description = buffer_desc(pitch * extent.height);
    ComPtr<ID3D12Resource> scratch;
    check_hr(device_.d3d()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &description,
                                                    D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                    IID_PPV_ARGS(&scratch)),
             "CreateCommittedResource(readback scratch)");
    sink.pResource = scratch.Get();
    sink.PlacedFootprint.Footprint.RowPitch = static_cast<UINT>(pitch);
    list_->CopyTextureRegion(&sink, 0, 0, 0, &origin, nullptr);
    D3D12_RESOURCE_STATES scratch_state = D3D12_RESOURCE_STATE_COPY_DEST;
    transition(list_.Get(), scratch.Get(), scratch_state, D3D12_RESOURCE_STATE_COPY_SOURCE);
    for (std::uint32_t row = 0; row < extent.height; ++row) {
        list_->CopyBufferRegion(destination.resource(), static_cast<UINT64>(row) * row_bytes,
                                scratch.Get(), static_cast<UINT64>(row) * pitch, row_bytes);
    }
    transient_.push_back(scratch);
}

void D3d12CommandList::copy_target_region(const rhi::RenderTarget& source_target,
                                          const rhi::Scissor& region,
                                          const rhi::RenderTarget& destination_target,
                                          rhi::Offset2D destination_offset) {
    require_recording("copy_target_region");
    if (pass_active_) {
        throw std::runtime_error("copy_target_region: render pass is still active");
    }
    const D3d12RenderTarget& source = target_cast(source_target);
    const D3d12RenderTarget& destination = target_cast(destination_target);
    if (&source == &destination) {
        throw std::invalid_argument("copy_target_region: source and destination are the same");
    }
    if (source.sample_count() != 1 || destination.sample_count() != 1 ||
        source.format() != destination.format()) {
        throw std::invalid_argument(
            "copy_target_region: both targets must be 1-sample and the same format");
    }
    if (!source.has_content) {
        throw std::invalid_argument(
            "copy_target_region: the source target has no rendered content");
    }
    const rhi::Scissor target_region{destination_offset.x, destination_offset.y, region.width,
                                     region.height};
    if (!inside(region, source.extent()) || !inside(target_region, destination.extent())) {
        throw std::invalid_argument("copy_target_region: region lies outside a target");
    }
    if (region.width == 0 || region.height == 0) {
        return;
    }

    transition(list_.Get(), source.image(), source.image_state,
               source.presentable() ? D3D12_RESOURCE_STATE_COPY_SOURCE : kReadable);
    transition(list_.Get(), destination.image(), destination.image_state,
               D3D12_RESOURCE_STATE_COPY_DEST);
    D3D12_TEXTURE_COPY_LOCATION origin{};
    origin.pResource = source.image();
    origin.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    D3D12_TEXTURE_COPY_LOCATION sink{};
    sink.pResource = destination.image();
    sink.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    const D3D12_BOX box{static_cast<UINT>(region.x),
                        static_cast<UINT>(region.y),
                        0,
                        static_cast<UINT>(region.x) + region.width,
                        static_cast<UINT>(region.y) + region.height,
                        1};
    list_->CopyTextureRegion(&sink, static_cast<UINT>(destination_offset.x),
                             static_cast<UINT>(destination_offset.y), 0, &origin, &box);
    // An offscreen destination is left readable as end_render_pass leaves a target; a swapchain
    // image goes back to PRESENT, and so does a swapchain source that was read.
    transition(list_.Get(), destination.image(), destination.image_state,
               destination.presentable() ? D3D12_RESOURCE_STATE_PRESENT : kReadable);
    if (source.presentable()) {
        transition(list_.Get(), source.image(), source.image_state, D3D12_RESOURCE_STATE_PRESENT);
    }
    destination.has_content = true;
}

void D3d12CommandList::blit_target(const rhi::RenderTarget& /*source*/,
                                   const rhi::RenderTarget& /*destination*/,
                                   rhi::Filter /*filter*/) {
    throw std::runtime_error("blit_target: the D3D12 backend has no filtered blit "
                             "(Swapchain::supports_scaled_present() is false)");
}

} // namespace tessera::rendering::d3d12
