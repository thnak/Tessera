// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/rhi/types.hpp"

#include <memory>

namespace tessera::rendering::d3d12 {

// The native Direct3D 12 backend's factory (docs/design/gpu/d3d12-backend.md).
//
// This header is plain C++ on purpose: no <d3d12.h>, no <dxgi*.h>, no COM types. Interface pointers
// live inside src/rendering/backend/d3d12/src/ and never appear in a header, so a caller above the
// RHI seam cannot accidentally depend on Direct3D.
//
// Only compiled when TESSERA_BUILD_D3D12 is ON (Windows). A caller that wants to be portable asks
// for rhi::Backend::D3D12 and handles the "not built in" case; there is no stub device, because a
// device that silently does nothing is worse than a missing symbol.

// Creates the D3D12 device on a hardware adapter (the high-performance one, or the adapter at
// DeviceDesc::device_index when that is >= 0) and falls back to the WARP software adapter when no
// hardware adapter can create a device. Throws std::runtime_error when nothing can, and
// std::invalid_argument when desc.backend is not Backend::D3D12. desc.validation turns on the D3D12
// and DXGI debug layers when the Graphics Tools feature is installed.
[[nodiscard]] std::unique_ptr<rhi::Device> create_d3d12_device(const rhi::DeviceDesc& desc);

// True when this process can create a D3D12 device at all (hardware or WARP). Cheap enough to ask
// once at startup; it creates and releases a device.
[[nodiscard]] bool d3d12_available();

} // namespace tessera::rendering::d3d12
