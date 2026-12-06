// SPDX-License-Identifier: MIT

// Metal compute (RHI 1.16/1.18/1.17, issue #946, docs/design/gpu/compute.md).
//
// Compute is recorded outside a render pass, in the same MTLCommandBuffer as the passes around it.
// A compute encoder has no state of its own, so the list keeps the pipeline, the storage buffers and
// the push block and replays them whenever it starts a new encoder (a render pass or a blit between
// two dispatches ends the previous one). Validation matches the null and Vulkan backends: the same
// misuse throws the same category of exception.
//
// Dispatches in one compute encoder run in order (the default dispatch type is serial) and the
// buffers are hazard-tracked, so `compute_barrier` is a buffer-scope memory barrier on top of that,
// kept so the documented contract holds on a device that tracks less.

#include "metal_command_list.hpp"

#include "tessera/rendering/rhi/texture_region.hpp"

#include <cstring>
#include <stdexcept>
#include <string>

namespace tessera::rendering::metal {
namespace {

// `dispatch` validates this on every backend, so a shader sized from the capability is accepted.
constexpr std::uint32_t kMaxDispatchCount = 65535;

[[nodiscard]] const MetalBuffer& as_buffer(const rhi::Buffer& buffer) {
    return static_cast<const MetalBuffer&>(buffer);
}

} // namespace

void MetalCommandList::require_compute_recordable(const char* what) const {
    if (in_pass_) {
        throw std::logic_error(std::string("metal ") + what +
                               ": compute is recorded outside a render pass");
    }
}

void MetalCommandList::ensure_compute_encoder() {
    if (compute_encoder_ != nil) {
        return;
    }
    ensure_command_buffer();
    end_encoder();
    compute_encoder_ = [command_buffer_ computeCommandEncoder];
    if (compute_encoder_ == nil) {
        throw std::runtime_error("metal: computeCommandEncoder failed");
    }
    if (compute_pipeline_ == nullptr) {
        return;
    }
    [compute_encoder_ setComputePipelineState:compute_pipeline_->state()];
    for (std::uint32_t slot = 0; slot < compute_buffers_.size(); ++slot) {
        if (compute_buffers_[slot] != nil) {
            [compute_encoder_ setBuffer:compute_buffers_[slot] offset:0 atIndex:slot];
        }
    }
    if (!compute_push_.empty()) {
        [compute_encoder_ setBytes:compute_push_.data()
                            length:compute_push_.size()
                           atIndex:compute_pipeline_->push_constant_index()];
    }
}

void MetalCommandList::bind_compute_pipeline(const rhi::ComputePipeline& pipeline) {
    require_compute_recordable("bind_compute_pipeline");
    compute_pipeline_ = &static_cast<const MetalComputePipeline&>(pipeline);
    // The buffers and the push block belong to the pipeline they were recorded for.
    compute_buffers_.fill(nil);
    compute_push_.clear();
    ensure_compute_encoder();
    [compute_encoder_ setComputePipelineState:compute_pipeline_->state()];
}

void MetalCommandList::bind_compute_buffer(std::uint32_t slot, const rhi::Buffer& buffer) {
    require_compute_recordable("bind_compute_buffer");
    if (compute_pipeline_ == nullptr) {
        throw std::logic_error("metal bind_compute_buffer: missing compute pipeline");
    }
    if (slot >= compute_pipeline_->storage_buffer_count()) {
        throw std::invalid_argument("metal bind_compute_buffer: slot " + std::to_string(slot) +
                                    " is outside the pipeline's storage buffers");
    }
    if (buffer.size() == 0) {
        throw std::invalid_argument("metal bind_compute_buffer: an empty buffer cannot be bound");
    }
    const MetalBuffer& metal_buffer = as_buffer(buffer);
    if (metal_buffer.usage() != rhi::BufferUsage::Storage) {
        throw std::invalid_argument(
            "metal bind_compute_buffer: the buffer was not created with BufferUsage::Storage");
    }
    compute_buffers_[slot] = metal_buffer.handle();
    ensure_compute_encoder();
    [compute_encoder_ setBuffer:metal_buffer.handle() offset:0 atIndex:slot];
}

void MetalCommandList::compute_push_constants(const void* data, std::size_t size) {
    require_compute_recordable("compute_push_constants");
    if (compute_pipeline_ == nullptr) {
        throw std::logic_error("metal compute_push_constants: missing compute pipeline");
    }
    if (size == 0 || size > compute_pipeline_->push_constant_size() || size % 4 != 0) {
        throw std::invalid_argument("metal compute_push_constants: size " + std::to_string(size) +
                                    " does not fit the pipeline's push-constant block");
    }
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    compute_push_.assign(bytes, bytes + size);
    ensure_compute_encoder();
    [compute_encoder_ setBytes:compute_push_.data()
                        length:compute_push_.size()
                       atIndex:compute_pipeline_->push_constant_index()];
}

void MetalCommandList::dispatch(std::uint32_t x, std::uint32_t y, std::uint32_t z) {
    require_compute_recordable("dispatch");
    if (compute_pipeline_ == nullptr) {
        throw std::logic_error("metal dispatch: missing compute pipeline");
    }
    if (x == 0 || y == 0 || z == 0 || x > kMaxDispatchCount || y > kMaxDispatchCount ||
        z > kMaxDispatchCount) {
        throw std::invalid_argument("metal dispatch: workgroup counts must be 1.." +
                                    std::to_string(kMaxDispatchCount));
    }
    ensure_compute_encoder();
    [compute_encoder_ dispatchThreadgroups:MTLSizeMake(x, y, z)
                     threadsPerThreadgroup:compute_pipeline_->threads_per_threadgroup()];
}

void MetalCommandList::dispatch_indirect(const rhi::Buffer& buffer, std::size_t offset) {
    require_compute_recordable("dispatch_indirect");
    if (compute_pipeline_ == nullptr) {
        throw std::logic_error("metal dispatch_indirect: missing compute pipeline");
    }
    const MetalBuffer& metal_buffer = as_buffer(buffer);
    if (metal_buffer.usage() != rhi::BufferUsage::Storage) {
        throw std::invalid_argument(
            "metal dispatch_indirect: the buffer was not created with BufferUsage::Storage");
    }
    constexpr std::size_t kArgumentBytes = 3 * sizeof(std::uint32_t);
    if (offset % 4 != 0 || offset > buffer.size() || buffer.size() - offset < kArgumentBytes) {
        throw std::invalid_argument("metal dispatch_indirect: offset " + std::to_string(offset) +
                                    " is not 4-byte aligned with 12 bytes inside the buffer");
    }
    ensure_compute_encoder();
    [compute_encoder_ dispatchThreadgroupsWithIndirectBuffer:metal_buffer.handle()
                                        indirectBufferOffset:offset
                                       threadsPerThreadgroup:compute_pipeline_
                                                                 ->threads_per_threadgroup()];
}

void MetalCommandList::compute_barrier() {
    require_compute_recordable("compute_barrier");
    ensure_compute_encoder();
    // Covers the indirect-argument read too: the arguments are a buffer a dispatch wrote.
    [compute_encoder_ memoryBarrierWithScope:MTLBarrierScopeBuffers];
}

void MetalCommandList::copy_buffer(const rhi::Buffer& source, rhi::Buffer& destination,
                                   std::size_t size) {
    require_compute_recordable("copy_buffer");
    if (size == 0 || size > source.size() || size > destination.size()) {
        throw std::invalid_argument("metal copy_buffer: size " + std::to_string(size) +
                                    " does not fit both buffers");
    }
    ensure_command_buffer();
    end_encoder();
    id<MTLBlitCommandEncoder> blit = [command_buffer_ blitCommandEncoder];
    if (blit == nil) {
        throw std::runtime_error("metal: blitCommandEncoder failed");
    }
    [blit copyFromBuffer:as_buffer(source).handle()
            sourceOffset:0
                toBuffer:as_buffer(destination).handle()
       destinationOffset:0
                    size:size];
    [blit endEncoding];
}

void MetalCommandList::copy_buffer_to_texture(const rhi::Buffer& source, rhi::Texture& destination,
                                              const rhi::BufferTextureCopy& copy) {
    require_compute_recordable("copy_buffer_to_texture");
    const MetalBuffer& from = as_buffer(source);
    auto& to = static_cast<MetalTexture&>(destination);
    if (from.usage() != rhi::BufferUsage::Staging && from.usage() != rhi::BufferUsage::Storage) {
        throw std::invalid_argument(
            "metal copy_buffer_to_texture: the source must be a Staging or Storage buffer");
    }
    if (to.sample_count() != 1 || to.levels() != 1) {
        throw std::invalid_argument(
            "metal copy_buffer_to_texture: the destination must have one sample and one level");
    }
    const std::size_t pitch =
        rhi::checked_buffer_texture_copy(to.extent(), to.format(), copy, from.size());
    if (pitch == 0) {
        return; // an empty region copies nothing
    }
    ensure_command_buffer();
    end_encoder();
    id<MTLBlitCommandEncoder> blit = [command_buffer_ blitCommandEncoder];
    if (blit == nil) {
        throw std::runtime_error("metal: blitCommandEncoder failed");
    }
    const rhi::TextureRegion& region = copy.region;
    [blit copyFromBuffer:from.handle()
              sourceOffset:copy.buffer_offset
         sourceBytesPerRow:pitch
       sourceBytesPerImage:pitch * region.height
                sourceSize:MTLSizeMake(region.width, region.height, 1)
                 toTexture:to.handle()
          destinationSlice:0
          destinationLevel:0
         destinationOrigin:MTLOriginMake(region.x, region.y, 0)];
    [blit endEncoding];
}

} // namespace tessera::rendering::metal
