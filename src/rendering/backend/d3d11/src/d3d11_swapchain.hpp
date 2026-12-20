// SPDX-License-Identifier: MIT

#pragma once

#include "d3d11_internal.hpp"

#include <expected>

namespace tessera::rendering::d3d11 {

// A DXGI swapchain on `desc.native_window` (an HWND). Flip model (FLIP_DISCARD, frame-latency
// waitable object) where the OS has it, and the blt model (DISCARD) on older systems: the
// old-device path this backend exists for. NotSupported for sRGB formats (flip buffers are UNORM),
// fewer than two images, no window, or a zero extent.
std::expected<std::unique_ptr<rhi::Swapchain>, rhi::SwapchainError>
create_d3d11_swapchain(D3d11Device& device, const rhi::SwapchainDesc& desc);

} // namespace tessera::rendering::d3d11
