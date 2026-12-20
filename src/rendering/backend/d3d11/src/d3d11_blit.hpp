// SPDX-License-Identifier: MIT
//
// The D3D11 backend's scaled copy (CommandList::blit_target): D3D11 has no stretching copy command,
// so a blit is one fullscreen-triangle draw that samples the source over the destination's whole
// extent (shaders/blit.hlsl).
#pragma once

#include "d3d11_internal.hpp"
#include "d3d11_targets.hpp"

namespace tessera::rendering::d3d11 {

// Throws std::invalid_argument for a multisampled target, a swapchain-image source, or a source
// that has never been rendered to, and std::runtime_error when the build has no blit program.
// Replaces the context's render target, viewport, scissor, shaders and pixel-stage bindings.
void blit_render_targets(D3d11Device& device, const D3d11RenderTarget& source,
                         D3d11RenderTarget& destination, rhi::Filter filter);

} // namespace tessera::rendering::d3d11
