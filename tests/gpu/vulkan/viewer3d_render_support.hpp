// SPDX-License-Identifier: MIT
//
// Shared rendering for the viewer slice-4 goldens: uploads a `viewer3d::Model` through the
// slice-4 renderer, records its draws into a fresh depth target and reads the pixels back.
// Mirrors the slice-3 draw3d_render_support shape (fresh target per render).

#pragma once

#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/vulkan/viewer3d_pipeline.hpp"
#include "tessera/ui/viewer3d/model.hpp"
#include "tessera/ui/viewer3d/viewer_renderer.hpp"
#include "viewer3d_scenes.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <vector>

namespace tessera::tests::gpu::viewer3d {

namespace rhi = tessera::rendering::rhi;

struct RenderedModel {
    tessera::ui::viewer3d::ViewerUpload upload;
};

// Uploads `model` through the slice-4 renderer, refusing before any allocation on the named
// errors (empty, no capability, ranges, caps).
[[nodiscard]] inline RenderedModel upload_model(rhi::Device& device,
                                                const tessera::ui::viewer3d::Model& model) {
    tessera::ui::viewer3d::ViewerRenderer renderer(device);
    auto uploaded = renderer.upload(model);
    if (!uploaded) {
        throw std::runtime_error(std::string("upload_model: ") +
                                 std::string(tessera::ui::viewer3d::to_string(uploaded.error())));
    }
    RenderedModel out;
    out.upload = std::move(*uploaded);
    return out;
}

// One program pair per alpha mode: Vulkan fills the SPIR-V words beside the portable fields
// (the renderer already set them), so the golden path reuses the production descriptors.
[[nodiscard]] inline rhi::PipelineDesc viewer_pipeline(bool unlit, bool depth_write) {
    return unlit ? tessera::rendering::vulkan::viewer3d_unlit_pipeline_desc(
                       rhi::TextureFormat::R8G8B8A8Unorm, 1, depth_write)
                 : tessera::rendering::vulkan::viewer3d_pbr_pipeline_desc(
                       rhi::TextureFormat::R8G8B8A8Unorm, 1, depth_write);
}

// Renders `model` into a fresh depth target and returns the resolved RGBA pixels. `size` is the
// square target extent.
[[nodiscard]] inline std::vector<std::uint8_t>
render_model(rhi::Device& device, const tessera::ui::viewer3d::Model& model,
             const tessera::ui::viewer3d::Mat4& view_projection, std::uint32_t size) {
    rhi::RenderTargetDesc target_desc;
    target_desc.extent = {size, size};
    target_desc.format = rhi::TextureFormat::R8G8B8A8Unorm;
    target_desc.clear_color = rhi::rgba8(10, 12, 16, 255);
    target_desc.load_op = rhi::LoadOp::Clear;
    target_desc.store_op = rhi::StoreOp::Store;
    target_desc.sample_count = 1;
    target_desc.depth_attachment = true;
    target_desc.depth_clear = 1.0F;
    const auto target = device.create_render_target(target_desc);
    const std::size_t pixels = static_cast<std::size_t>(size) * size * 4U;
    const auto readback = device.create_buffer({pixels, rhi::BufferUsage::Readback});

    RenderedModel rendered = upload_model(device, model);
    // Depth write follows the alpha mode (opaque and mask write, BLEND only tests):
    // the blend-sorted golden needs all four program variants.
    tessera::ui::viewer3d::ViewerRenderer renderer(device);
    const auto unlit_opaque = device.create_pipeline(viewer_pipeline(true, true));
    const auto unlit_read = device.create_pipeline(viewer_pipeline(true, false));
    const auto pbr_opaque = device.create_pipeline(viewer_pipeline(false, true));
    const auto pbr_read = device.create_pipeline(viewer_pipeline(false, false));
    const auto commands = device.create_command_list();
    commands->begin_render_pass(*target, target_desc);
    commands->set_viewport(
        rhi::Viewport{0.0F, 0.0F, static_cast<float>(size), static_cast<float>(size), 0.0F, 1.0F});
    commands->set_scissor(rhi::Scissor{0, 0, size, size});
    const auto drawn = renderer.draw_into(*commands, rendered.upload, model, view_projection,
                                          *unlit_opaque, *unlit_read, *pbr_opaque, *pbr_read);
    if (!drawn) {
        throw std::runtime_error("render_model: " + drawn.error().message);
    }
    commands->end_render_pass();
    commands->copy_target_to_buffer(*target, *readback);
    commands->submit();

    std::vector<std::uint8_t> out(pixels);
    readback->read(out.data(), out.size());
    return out;
}

} // namespace tessera::tests::gpu::viewer3d
