// SPDX-License-Identifier: MIT

#pragma once

#include "d3d12_resources.hpp"

namespace tessera::rendering::d3d12 {

// DXGI flip-model swapchain on the device's direct queue.
std::expected<std::unique_ptr<rhi::Swapchain>, rhi::SwapchainError>
create_d3d12_swapchain(D3d12Device& device, const rhi::SwapchainDesc& desc);

} // namespace tessera::rendering::d3d12
