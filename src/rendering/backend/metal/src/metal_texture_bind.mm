// SPDX-License-Identifier: MIT

// Texture and sampler binding for the Metal backend (ADR-053; RHI 1.3 sampled targets, RHI 1.7
// texture arrays).
//
// The cross-compiled MSL splits what Vulkan calls a combined image sampler into `texture(n)` and
// `sampler(n)` arguments, so a texture is useless without its sampler state: every bind here sets
// both at the same index. The states are created with the device (eight combinations of filter,
// address mode and mip chain), so a bind allocates nothing.

#include "metal_command_list.hpp"

#include "tessera/rendering/gpu/shader_ids.hpp"

#include <stdexcept>
#include <string>
#include <vector>

namespace tessera::rendering::metal {
namespace {

[[nodiscard]] const MetalTexture& as_texture(const rhi::Texture& texture) {
    return static_cast<const MetalTexture&>(texture);
}

[[nodiscard]] const MetalRenderTarget& as_target(const rhi::RenderTarget& target) {
    return static_cast<const MetalRenderTarget&>(target);
}

[[nodiscard]] std::size_t sampler_index(rhi::Filter filter, rhi::AddressMode address,
                                        bool mip_chain) {
    return (filter == rhi::Filter::Linear ? 4U : 0U) + (address == rhi::AddressMode::Repeat ? 2U : 0U) +
           (mip_chain ? 1U : 0U);
}

} // namespace

std::array<id<MTLSamplerState>, 8> make_samplers(id<MTLDevice> device) {
    std::array<id<MTLSamplerState>, 8> states{};
    for (const rhi::Filter filter : {rhi::Filter::Nearest, rhi::Filter::Linear}) {
        for (const rhi::AddressMode address :
             {rhi::AddressMode::ClampToEdge, rhi::AddressMode::Repeat}) {
            for (const bool mip_chain : {false, true}) {
                MTLSamplerDescriptor* descriptor = [[MTLSamplerDescriptor alloc] init];
                const MTLSamplerMinMagFilter min_mag = filter == rhi::Filter::Linear
                                                           ? MTLSamplerMinMagFilterLinear
                                                           : MTLSamplerMinMagFilterNearest;
                descriptor.minFilter = min_mag;
                descriptor.magFilter = min_mag;
                // Vulkan blends mip levels only for a linearly filtered chain; a single-level
                // texture never leaves level 0, so its sampler is not mipmapped at all.
                descriptor.mipFilter = !mip_chain                      ? MTLSamplerMipFilterNotMipmapped
                                       : filter == rhi::Filter::Linear ? MTLSamplerMipFilterLinear
                                                                       : MTLSamplerMipFilterNearest;
                const MTLSamplerAddressMode mode = address == rhi::AddressMode::Repeat
                                                       ? MTLSamplerAddressModeRepeat
                                                       : MTLSamplerAddressModeClampToEdge;
                descriptor.sAddressMode = mode;
                descriptor.tAddressMode = mode;
                descriptor.rAddressMode = mode;
                id<MTLSamplerState> state = [device newSamplerStateWithDescriptor:descriptor];
                if (state == nil) {
                    throw std::runtime_error("metal: newSamplerStateWithDescriptor failed");
                }
                states[sampler_index(filter, address, mip_chain)] = state;
            }
        }
    }
    return states;
}

id<MTLSamplerState> MetalDevice::sampler(rhi::Filter filter, rhi::AddressMode address,
                                         bool mip_chain) const {
    return samplers_[sampler_index(filter, address, mip_chain)];
}

std::uint32_t MetalDevice::texture_array_capacity() const {
    const MslProgram* program = find_msl_program(gpu::kBatched2dArrayShaderId);
    return program != nullptr ? program->fragment_texture_array_size : 0;
}

void MetalCommandList::remember_texture(std::uint32_t slot, id<MTLTexture> texture,
                                        id<MTLSamplerState> sampler) {
    bool replaced = false;
    for (PendingTexture& pending : pending_textures_) {
        if (pending.slot == slot) {
            pending = {slot, texture, sampler};
            replaced = true;
            break;
        }
    }
    if (!replaced) {
        pending_textures_.push_back({slot, texture, sampler});
    }
    if (encoder_ != nil) {
        [encoder_ setFragmentTexture:texture atIndex:slot];
        [encoder_ setFragmentSamplerState:sampler atIndex:slot];
    }
}

void MetalCommandList::bind_texture(std::uint32_t slot, const rhi::Texture& texture) {
    // A texture bind outside a pass is legal and common: the usual order is bind_pipeline ->
    // bind_texture -> begin_render_pass. Metal can only record it on an encoder, so it is held
    // here and applied when the encoder opens. Dropping it silently would draw with an unbound
    // texture, which is a wrong picture rather than an error.
    const MetalTexture& concrete = as_texture(texture);
    remember_texture(slot, concrete.handle(), concrete.sampler());
}

void MetalCommandList::bind_sampled_target(std::uint32_t slot, const rhi::RenderTarget& target) {
    require_outside_pass("bind_sampled_target");
    if (target.presentable()) {
        throw std::invalid_argument("metal bind_sampled_target: a swapchain image is not samplable");
    }
    // Metal has no image layouts, so binding a target as a texture needs no transition: the
    // previous encoder already stored it. The target's readable image (the resolve image for a 4x
    // target) is what readback and sampling observe, so that is what gets bound, read with the
    // filter and address mode the target was created with.
    remember_texture(slot, as_target(target).readable(),
                     device_.sampler(target.filter(), target.address(), false));
}

void MetalCommandList::bind_texture_array(std::uint32_t slot,
                                          const std::vector<const rhi::Texture*>& textures) {
    // An empty array is a no-op on every backend, so a caller that resolves no textures this batch
    // does not have to special-case the call.
    if (textures.empty()) {
        return;
    }
    if (pipeline_ == nullptr) {
        throw std::runtime_error("bind_texture_array: missing pipeline");
    }
    const std::uint32_t capacity = device_.texture_array_capacity();
    if (capacity == 0 || pipeline_->texture_array_size() == 0) {
        throw std::runtime_error("bind_texture_array: this device or pipeline has no texture array");
    }
    if (textures.size() > capacity) {
        throw std::invalid_argument("bind_texture_array: " + std::to_string(textures.size()) +
                                    " textures exceed the array capacity " +
                                    std::to_string(capacity));
    }
    // The shader's arrays are `capacity` long and the call binds fewer. Metal needs every entry
    // of a declared array to be a valid texture, so the tail repeats the first (a vertex never
    // indexes it: the renderer's slots are below the count it binds).
    const MetalTexture& first = as_texture(*textures.front());
    for (std::uint32_t index = 0; index < capacity; ++index) {
        const MetalTexture& texture =
            index < textures.size() ? as_texture(*textures[index]) : first;
        remember_texture(slot + index, texture.handle(), texture.sampler());
    }
}

} // namespace tessera::rendering::metal
