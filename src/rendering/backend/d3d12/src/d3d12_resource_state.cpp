// SPDX-License-Identifier: MIT
//
// Abstract resource-state transitions on D3D12 (RHI 1.31, ADR-146, issue #1854). Each entry maps
// to one D3D12 transition barrier; render target state is the tracked `image_state` the command
// list already maintains so later implicit operations stay consistent.

#include "d3d12_command_list.hpp"

#include <stdexcept>
#include <string>

namespace tessera::rendering::d3d12 {
namespace {

D3D12_RESOURCE_STATES state_for(rhi::ResourceState state) {
    switch (state) {
    case rhi::ResourceState::Undefined:
        return D3D12_RESOURCE_STATE_COMMON;
    case rhi::ResourceState::ShaderRead:
    case rhi::ResourceState::StorageRead:
        return D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE |
               D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    case rhi::ResourceState::ColorAttachment:
        return D3D12_RESOURCE_STATE_RENDER_TARGET;
    case rhi::ResourceState::DepthAttachment:
        return D3D12_RESOURCE_STATE_DEPTH_WRITE;
    case rhi::ResourceState::TransferSrc:
        return D3D12_RESOURCE_STATE_COPY_SOURCE;
    case rhi::ResourceState::TransferDst:
        return D3D12_RESOURCE_STATE_COPY_DEST;
    case rhi::ResourceState::StorageWrite:
        return D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    case rhi::ResourceState::Present:
        return D3D12_RESOURCE_STATE_PRESENT;
    }
    return D3D12_RESOURCE_STATE_COMMON;
}

} // namespace

void D3d12CommandList::transition_resources(
    std::span<const rhi::ResourceStateTransition> transitions) {
    require_recording("transition_resources");
    if (pass_active_) {
        throw std::logic_error("transition_resources: render pass is still active");
    }
    if (transitions.empty()) {
        return;
    }
    for (const rhi::ResourceStateTransition& transition : transitions) {
        rhi::validate_resource_state_transition(
            transition, transition.target != nullptr ? transition.target->presentable() : false);
    }
    for (const rhi::ResourceStateTransition& entry : transitions) {
        if (entry.external != nullptr) {
            use_external_texture(*entry.external); // implicit promotion from COMMON, no barrier
            continue;
        }
        if (entry.before == entry.after) {
            continue;
        }
        if (entry.target != nullptr) {
            const auto& target = static_cast<const D3d12RenderTarget&>(*entry.target);
            d3d12::transition(list_.Get(), target.image(), target.image_state,
                              state_for(entry.after));
        } else if (entry.texture != nullptr) {
            const auto& texture = static_cast<const D3d12Texture&>(*entry.texture);
            D3D12_RESOURCE_STATES tracked = state_for(entry.before);
            d3d12::transition(list_.Get(), texture.resource(), tracked, state_for(entry.after));
        }
        // D3D12 upload/readback-heap buffers have no transitionable resource states; the abstract
        // Buffer states are validated above and need no barrier here.
    }
}

} // namespace tessera::rendering::d3d12
