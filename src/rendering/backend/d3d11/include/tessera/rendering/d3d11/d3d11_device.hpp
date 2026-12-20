// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/rhi/types.hpp"

#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

namespace tessera::rendering::d3d11 {

// The native Direct3D 11 backend's factory (ADR-150). It is the old-device backend: it targets
// feature level 11_0 and reports what it cannot do through the RHI's `supports_*` queries, so the
// renderer takes its fallback paths instead of finding a missing feature at draw time.
//
// Plain C++ on purpose, like the D3D12 header: no <d3d11.h>, no COM types. Only compiled when
// TESSERA_BUILD_D3D11 is ON (Windows); there is no stub device.
//
// Slices 1-3 implement the device, buffers, textures, 1-sample color render targets, clears,
// copies, readback, and the batched 2D pipeline with draws, sampled images and storage buffers.
// Blits and swapchains throw or report unsupported, naming the missing slice, until they land.

// Creates the D3D11 device on a hardware adapter (the high-performance one, or the adapter at
// DeviceDesc::device_index when that is >= 0) and falls back to the WARP software adapter when no
// hardware adapter can create a feature level 11_0 device. Throws std::runtime_error when nothing
// can, and std::invalid_argument when desc.backend is not Backend::D3D11. desc.validation turns on
// the D3D11 debug layer when the Graphics Tools feature is installed; its messages go to stderr.
[[nodiscard]] std::unique_ptr<rhi::Device> create_d3d11_device(const rhi::DeviceDesc& desc);

// True when this process can create a feature level 11_0 device at all (hardware or WARP).
[[nodiscard]] bool d3d11_available();

// True when `device` came from `create_d3d11_device` and runs on the WARP software adapter.
[[nodiscard]] bool d3d11_is_software(const rhi::Device& device);

// The shader ids this build can create pipelines for; empty when it was configured without
// TESSERA_SHADER_CROSS (or without fxc), in which case `create_pipeline` throws.
[[nodiscard]] std::vector<std::string_view> d3d11_shader_ids();

// Reads level 0 of `texture` back to tightly packed bytes through a staging copy. A test hook for
// slice 1, which has no command list yet; the RHI route (`copy_target_to_buffer`) replaces it.
// `device` and `texture` must be a D3D11 device and a texture it created (checked by backend tag
// only: the repo avoids RTTI). Throws std::runtime_error on a GPU failure.
[[nodiscard]] std::vector<std::uint8_t> debug_read_texture(rhi::Device& device,
                                                           const rhi::Texture& texture);

} // namespace tessera::rendering::d3d11
