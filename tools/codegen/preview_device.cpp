// SPDX-License-Identifier: MIT

#include "preview_device.hpp"
#include "scene_frame.hpp"
#include "tessera/rendering/null/null_device.hpp"

#include <exception>

#if defined(TESSERA_SCENE_FRAME_HAS_VULKAN)
#include "tessera/rendering/vulkan/batched2d_pipeline.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#endif

namespace tessera::compiler::codegen::cli {

namespace rhi = tessera::rendering::rhi;

std::unique_ptr<rhi::Device> create_preview_device(std::string_view backend, std::string& error) {
    if (backend == "null") {
        return tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    }
#if defined(TESSERA_SCENE_FRAME_HAS_VULKAN)
    if (backend == "vulkan" || backend == "lavapipe" || backend.empty()) {
        rhi::DeviceDesc desc;
        desc.backend = rhi::Backend::Vulkan;
        desc.validation = false;
        desc.device_index = -1;
        try {
            return tessera::rendering::vulkan::create_vulkan_device(desc);
        } catch (const std::exception& failure) {
            error = std::string("no Vulkan device: ") + failure.what();
            return nullptr;
        }
    }
    error = "unknown backend `" + std::string(backend) + "`; use vulkan or null";
    return nullptr;
#else
    error = "this build has no Vulkan backend; pass --backend null";
    return nullptr;
#endif
}

rhi::PipelineDesc preview_pipeline([[maybe_unused]] const rhi::Device& device) {
#if defined(TESSERA_SCENE_FRAME_HAS_VULKAN)
    if (device.backend() == rhi::Backend::Vulkan) {
        return tessera::rendering::vulkan::batched2d_pipeline_desc(
            rhi::TextureFormat::R8G8B8A8Unorm, 1);
    }
#endif
    return scene_frame_pipeline_desc(rhi::TextureFormat::R8G8B8A8Unorm, 1);
}

} // namespace tessera::compiler::codegen::cli
