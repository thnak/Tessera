// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/device.hpp"

#include <memory>
#include <string>
#include <string_view>

// The offscreen device of the design-time tools: `vulkan` (lavapipe in CI; the default where this
// build has it) or `null` (records the commands, writes no pixels).
namespace tessera::compiler::codegen::cli {

[[nodiscard]] std::unique_ptr<tessera::rendering::rhi::Device>
create_preview_device(std::string_view backend, std::string& error);
// The batched-2D pipeline `device` needs.
[[nodiscard]] tessera::rendering::rhi::PipelineDesc
preview_pipeline(const tessera::rendering::rhi::Device& device,
                 tessera::rendering::rhi::TextureFormat format =
                     tessera::rendering::rhi::TextureFormat::R8G8B8A8Unorm);

} // namespace tessera::compiler::codegen::cli
